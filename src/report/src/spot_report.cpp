// src/report — MM-T28 Spot Report exporter implementation.
#include "mm/report/SpotReport.h"

#include <cmath>
#include <cstdio>
#include <sstream>
#include <unordered_map>

namespace mm::report
{
namespace
{
std::string htmlEscape(const std::string& s)
{
    std::string out;
    out.reserve(s.size());
    for (const char c : s)
    {
        switch (c)
        {
            case '&':  out += "&amp;"; break;
            case '<':  out += "&lt;"; break;
            case '>':  out += "&gt;"; break;
            case '"':  out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default:   out.push_back(c); break;
        }
    }
    return out;
}

std::string jsonEscape(const std::string& s)
{
    std::string out;
    out.reserve(s.size() + 2);
    out.push_back('"');
    for (const char c : s)
    {
        switch (c)
        {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '<':  out += "\\u003c"; break; // prevent </script> breakout
            case '>':  out += "\\u003e"; break;
            default:   out.push_back(c); break;
        }
    }
    out.push_back('"');
    return out;
}

std::string fmt(double v, int prec = 2)
{
    if (!std::isfinite(v))
        return "n/a";
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", prec, v);
    return std::string(buf);
}

std::string fmtSigned(double v, int prec = 2)
{
    if (!std::isfinite(v))
        return "n/a";
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%+.*f", prec, v);
    return std::string(buf);
}

std::string fmtTimeMs(std::int64_t ms)
{
    const std::int64_t totalSec = ms / 1000;
    const std::int64_t mins = totalSec / 60;
    const std::int64_t secs = totalSec % 60;
    const std::int64_t tenths = (ms % 1000) / 100;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%lld:%02lld.%lld",
                  static_cast<long long>(mins),
                  static_cast<long long>(secs),
                  static_cast<long long>(tenths));
    return std::string(buf);
}
} // namespace

SpotReportData collectSpotReportData(store::Store& store,
                                     const albummodel::AlbumSnapshot& snap,
                                     const store::ThresholdConfig& thresholds)
{
    SpotReportData d;
    d.snapshot = snap;
    d.alerts = alertengine::evaluateAlbumAlerts(snap, thresholds, &d.alertCounts);

    for (std::size_t i = 0; i < snap.tracks.size(); ++i)
    {
        const auto& t = snap.tracks[i];
        const auto sp = store.spotsForTrack(t.trackId);
        d.spots.insert(d.spots.end(), sp.begin(), sp.end());

        const auto persisted = store.suggestionsForTrack(t.trackId);
        const auto sugs = alertengine::generateTrackSuggestions(t, snap.stats, d.alerts[i], thresholds, persisted);
        for (const auto& sg : sugs)
            if (!sg.dismissed)
                d.suggestions.push_back(sg);
    }
    return d;
}

std::string renderPlainText(const SpotReportData& data)
{
    std::ostringstream out;
    const auto& s = data.snapshot.stats;
    out << "# MasterMultiTracks Spot Report — " << data.snapshot.name << "\n";
    out << "Target: " << fmt(s.targetLufs) << " LUFS"
        << (s.hasCustomTarget ? " (custom)" : " (album average)")
        << " | Album Average: " << (s.valid ? fmt(s.meanIntegratedLufs) + " LUFS" : "n/a")
        << " | Spread: " << fmt(s.spreadLu) << " LU\n";
    out << "Alerts: " << data.alertCounts.totalChips()
        << " (Loud: " << data.alertCounts.loud
        << ", Quiet: " << data.alertCounts.quiet
        << ", Clip: " << data.alertCounts.clip << ")\n\n";

    if (data.alertCounts.totalChips() == 0 && data.spots.empty())
        out << "No alerts or spot notes recorded.\n\n";

    out << "## Tracks\n";
    for (std::size_t i = 0; i < data.snapshot.tracks.size(); ++i)
    {
        const auto& t = data.snapshot.tracks[i];
        const auto& a = data.alerts[i];
        out << "- " << t.displayName;
        if (t.isTrimActive())
            out << " [trimmed]";
        if (t.excluded)
            out << " [excluded]";
        out << ": " << fmt(t.active.integratedLufs) << " LUFS ("
            << fmtSigned(t.gainOffsetLu) << " LU), TP "
            << fmt(t.active.truePeakDbtp) << " dBTP, LRA "
            << fmt(t.active.lraLu, 1) << " LU, PSR "
            << fmt(t.active.psrDb, 1) << " LU";
        if (a.loudChip) out << " [LOUD]";
        if (a.quietChip) out << " [QUIET]";
        if (a.clipChip) out << " [CLIP]";
        out << "\n";

        for (const auto& sp : data.spots)
        {
            if (sp.trackId != t.trackId)
                continue;
            out << "    * Spot @ " << fmtTimeMs(sp.tMs);
            if (sp.freqHz.has_value())
                out << " (" << fmt(*sp.freqHz, 0) << " Hz)";
            if (!sp.note.empty())
                out << ": " << sp.note;
            out << "\n";
        }
        for (const auto& sg : data.suggestions)
        {
            if (sg.trackId != t.trackId)
                continue;
            out << "    > Suggestion [" << sg.ruleKind << "]: " << sg.body << "\n";
        }
    }
    return out.str();
}

std::string renderInteractiveHtml(const SpotReportData& data)
{
    // Build embedded JSON payload (strictly local, zero network requests).
    std::ostringstream json;
    json << "{\"album\":" << jsonEscape(data.snapshot.name)
         << ",\"target\":" << fmt(data.snapshot.stats.targetLufs)
         << ",\"customTarget\":" << (data.snapshot.stats.hasCustomTarget ? "true" : "false")
         << ",\"mean\":" << (data.snapshot.stats.valid ? fmt(data.snapshot.stats.meanIntegratedLufs) : "null")
         << ",\"spread\":" << fmt(data.snapshot.stats.spreadLu)
         << ",\"counts\":{\"total\":" << data.alertCounts.totalChips()
         << ",\"loud\":" << data.alertCounts.loud
         << ",\"quiet\":" << data.alertCounts.quiet
         << ",\"clip\":" << data.alertCounts.clip << "}"
         << ",\"tracks\":[";

    for (std::size_t i = 0; i < data.snapshot.tracks.size(); ++i)
    {
        if (i > 0) json << ",";
        const auto& t = data.snapshot.tracks[i];
        const auto& a = data.alerts[i];

        json << "{\"name\":" << jsonEscape(t.displayName)
             << ",\"reading\":" << jsonEscape(t.isTrimActive() ? "trimmed" : "full")
             << ",\"excluded\":" << (t.excluded ? "true" : "false")
             << ",\"lufs\":" << fmt(t.active.integratedLufs)
             << ",\"gain\":" << fmt(t.gainOffsetLu)
             << ",\"tp\":" << fmt(t.active.truePeakDbtp)
             << ",\"lra\":" << fmt(t.active.lraLu, 1)
             << ",\"psr\":" << fmt(t.active.psrDb, 1)
             << ",\"alerts\":[";
        bool firstA = true;
        auto addA = [&](const char* k)
        {
            if (!firstA) json << ",";
            firstA = false;
            json << jsonEscape(k);
        };
        if (a.loudChip) addA("Loud");
        if (a.quietChip) addA("Quiet");
        if (a.clipChip) addA("Clip");
        json << "],\"spots\":[";
        bool firstS = true;
        for (const auto& sp : data.spots)
        {
            if (sp.trackId != t.trackId) continue;
            if (!firstS) json << ",";
            firstS = false;
            json << "{\"time\":" << jsonEscape(fmtTimeMs(sp.tMs))
                 << ",\"freq\":" << (sp.freqHz.has_value() ? fmt(*sp.freqHz, 0) : "null")
                 << ",\"note\":" << jsonEscape(sp.note) << "}";
        }
        json << "],\"suggestions\":[";
        bool firstG = true;
        for (const auto& sg : data.suggestions)
        {
            if (sg.trackId != t.trackId) continue;
            if (!firstG) json << ",";
            firstG = false;
            json << "{\"kind\":" << jsonEscape(sg.ruleKind)
                 << ",\"body\":" << jsonEscape(sg.body) << "}";
        }
        json << "]}";
    }
    json << "]}";

    std::ostringstream html;
    html << "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n"
         << "<title>Spot Report — " << htmlEscape(data.snapshot.name) << "</title>\n"
         << "<style>\n"
         << "body{font-family:system-ui,-apple-system,sans-serif;background:#121418;color:#e6eaf0;margin:24px;}\n"
         << "h1{margin:0 0 6px;font-size:22px;} .meta{color:#9aa4b2;margin-bottom:16px;font-size:14px;}\n"
         << ".filters{display:flex;gap:8px;margin-bottom:16px;flex-wrap:wrap;}\n"
         << "button{background:#1f242d;color:#e6eaf0;border:1px solid #353d4b;border-radius:6px;padding:6px 12px;cursor:pointer;}\n"
         << "button.active{background:#2d6cdf;border-color:#4b86f0;}\n"
         << "table{width:100%;border-collapse:collapse;font-size:14px;}\n"
         << "th,td{padding:8px 10px;border-bottom:1px solid #262c36;text-align:left;vertical-align:top;}\n"
         << "th{color:#9aa4b2;font-weight:600;}\n"
         << ".chip{display:inline-block;padding:2px 7px;border-radius:10px;font-size:12px;margin-right:4px;font-weight:600;}\n"
         << ".chip-Loud{background:#d97706;color:#fff;} .chip-Quiet{background:#2563eb;color:#fff;} .chip-Clip{background:#dc2626;color:#fff;}\n"
         << ".sub{color:#9aa4b2;font-size:12px;margin-top:4px;}\n"
         << ".empty{padding:14px;background:#1a1e25;border-radius:6px;color:#9aa4b2;}\n"
         << "</style>\n</head>\n<body>\n"
         << "<h1>Spot Report — " << htmlEscape(data.snapshot.name) << "</h1>\n"
         << "<div class=\"meta\">Target: <strong>" << fmt(data.snapshot.stats.targetLufs) << " LUFS</strong>"
         << (data.snapshot.stats.hasCustomTarget ? " (custom)" : " (album avg)")
         << " &middot; Spread: <strong>" << fmt(data.snapshot.stats.spreadLu) << " LU</strong>"
         << " &middot; Alerts: <strong>" << data.alertCounts.totalChips() << "</strong>"
         << " (Loud " << data.alertCounts.loud << ", Quiet " << data.alertCounts.quiet
         << ", Clip " << data.alertCounts.clip << ")</div>\n"
         << "<div class=\"filters\">\n"
         << "  <button id=\"f-all\" class=\"active\" onclick=\"setFilter('all')\">All Tracks</button>\n"
         << "  <button id=\"f-alerts\" onclick=\"setFilter('alerts')\">With Alerts (" << data.alertCounts.totalChips() << ")</button>\n"
         << "  <button id=\"f-notes\" onclick=\"setFilter('notes')\">With Spots/Notes (" << data.spots.size() << ")</button>\n"
         << "</div>\n"
         << (data.alertCounts.totalChips() == 0 ? "<div class=\"empty\" id=\"no-alerts-banner\">No active alerts.</div>\n" : "")
         << "<table><thead><tr><th>Track</th><th>LUFS</th><th>Gain</th><th>True Peak</th><th>LRA</th><th>PSR</th><th>Alerts &amp; Notes</th></tr></thead>"
         << "<tbody id=\"rows\"></tbody></table>\n"
         << "<script>\nconst REPORT_DATA = " << json.str() << ";\n"
         << "let currentFilter = 'all';\n"
         << "function setFilter(f){currentFilter=f;document.querySelectorAll('.filters button').forEach(b=>b.classList.remove('active'));"
         << "document.getElementById('f-'+f).classList.add('active');render();}\n"
         << "function esc(s){return String(s).replace(/[&<>\"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','\"':'&quot;',\"'\":'&#39;'}[c]));}\n"
         << "function render(){const tb=document.getElementById('rows');tb.innerHTML='';\n"
         << "REPORT_DATA.tracks.filter(t=>currentFilter==='all'||(currentFilter==='alerts'&&t.alerts.length>0)||(currentFilter==='notes'&&t.spots.length>0)).forEach(t=>{\n"
         << "const chips=t.alerts.map(a=>'<span class=\"chip chip-'+a+'\">'+a+'</span>').join('');\n"
         << "const spots=t.spots.map(s=>'<div class=\"sub\">Spot @ '+esc(s.time)+(s.freq?' ('+s.freq+' Hz)':'')+(s.note?': '+esc(s.note):'')+'</div>').join('');\n"
         << "const sugs=t.suggestions.map(g=>'<div class=\"sub\">Suggestion: '+esc(g.body)+'</div>').join('');\n"
         << "const tr=document.createElement('tr');tr.innerHTML='<td>'+esc(t.name)+(t.reading==='trimmed'?' <small>[trimmed]</small>':'')+'</td>'"
         << "+'<td>'+t.lufs+'</td><td>'+(t.gain>=0?'+':'')+t.gain+'</td><td>'+t.tp+'</td><td>'+t.lra+'</td><td>'+t.psr+'</td><td>'+chips+spots+sugs+'</td>';\n"
         << "tb.appendChild(tr);});}\nrender();\n</script>\n</body>\n</html>\n";
    return html.str();
}

} // namespace mm::report
