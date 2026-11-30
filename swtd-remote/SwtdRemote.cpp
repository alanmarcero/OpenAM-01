#include "SwtdRemote.h"

#include "qrcodegen/qrcodegen.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

// qrcodegen (MIT, Project Nayuki) is compiled as part of this file, so a plugin adds one source file only.
#include "qrcodegen/qrcodegen.cpp"

namespace swtd::remote
{
    static juce::int64 msNow() { return (juce::int64) juce::Time::getMillisecondCounter(); }

    // =============================================================================================
    // HTTP bits

    static int hexVal (char c)
    {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    std::string urlDecode (const std::string& s)
    {
        std::string out;
        out.reserve (s.size());
        for (size_t i = 0; i < s.size(); ++i)
        {
            if (s[i] == '+') out += ' ';
            else if (s[i] == '%' && i + 2 < s.size() && hexVal (s[i + 1]) >= 0 && hexVal (s[i + 2]) >= 0)
            {
                out += (char) (hexVal (s[i + 1]) * 16 + hexVal (s[i + 2]));
                i += 2;
            }
            else out += s[i];
        }
        return out;
    }

    HttpRequest parseHttpRequest (const std::string& head)
    {
        HttpRequest r;
        const auto lineEnd = head.find ("\r\n");
        const std::string line = head.substr (0, lineEnd);
        const auto sp1 = line.find (' ');
        if (sp1 == std::string::npos) return r;
        const auto sp2 = line.find (' ', sp1 + 1);
        if (sp2 == std::string::npos) return r;
        if (line.compare (sp2 + 1, 5, "HTTP/") != 0) return r;

        r.method = line.substr (0, sp1);
        const std::string target = line.substr (sp1 + 1, sp2 - sp1 - 1);
        if (target.empty() || target[0] != '/' || target.size() > 2048) return r;

        const auto q = target.find ('?');
        r.path = urlDecode (target.substr (0, q));
        if (q != std::string::npos)
        {
            const std::string qs = target.substr (q + 1);
            size_t start = 0;
            while (start <= qs.size())
            {
                auto amp = qs.find ('&', start);
                if (amp == std::string::npos) amp = qs.size();
                const std::string part = qs.substr (start, amp - start);
                if (! part.empty())
                {
                    const auto eq = part.find ('=');
                    r.query[urlDecode (part.substr (0, eq))] = eq == std::string::npos ? "" : urlDecode (part.substr (eq + 1));
                }
                start = amp + 1;
            }
        }
        r.ok = r.path.find ("..") == std::string::npos;
        return r;
    }

    juce::String jsonString (const juce::String& s)
    {
        juce::String out ("\"");
        for (auto p = s.getCharPointer(); ! p.isEmpty(); ++p)
        {
            const auto c = *p;
            switch (c)
            {
                case '"':  out << "\\\""; break;
                case '\\': out << "\\\\"; break;
                case '\n': out << "\\n"; break;
                case '\r': out << "\\r"; break;
                case '\t': out << "\\t"; break;
                default:
                    if (c < 0x20) out << "\\u" << juce::String::toHexString ((int) c).paddedLeft ('0', 4);
                    else out << juce::String::charToString (c);
            }
        }
        return out << "\"";
    }

    bool sameSecret (const std::string& a, const std::string& b)
    {
        unsigned diff = (unsigned) (a.size() ^ b.size());
        for (size_t i = 0; i < a.size(); ++i) diff |= (unsigned) (a[i] ^ (i < b.size() ? b[i] : 0));
        return diff == 0;
    }

    static juce::String pageHtml()
    {
        static const char* const parts[] = {
           #include "SwtdRemotePage.inc"
        };
        juce::String s;
        for (auto* p : parts) s << juce::String::fromUTF8 (p);
        return s;
    }

    // =============================================================================================
    // Server: one listening thread, one short request per connection (the page polls).

    class Server : private juce::Thread
    {
    public:
        std::function<void (juce::String action, juce::String id, double value, juce::String payload)> onCommand;   // message thread

        Server() : juce::Thread ("SWTD phone remote") {}
        ~Server() override { alive->store (false); stop(); }

        // several connections at once: a browser opens spare ones that send nothing for a while, and one of them
        // must not hold up the page and the polling behind it
        static constexpr int workers = 6, maxWaiting = 24;

        bool start (int firstPort, int count, const juce::String& secret)
        {
            stop();
            key = secret.toStdString();
            for (int p = firstPort; p < firstPort + count; ++p)
            {
                if (listener.createListener (p))
                {
                    boundPort = p;
                    running = true;
                    startThread();
                    return true;
                }
            }
            return false;
        }

        void stop()
        {
            if (! running.exchange (false)) return;
            signalThreadShouldExit();
            listener.close();
            stopThread (3000);
            pool.removeAllJobs (true, 3000);
            boundPort = 0;
            const juce::ScopedLock sl (lock);
            lastSeen.clear();
        }

        bool isRunning() const { return running.load(); }
        int port() const { return boundPort.load(); }

        void setLayout (const juce::String& j) { const juce::ScopedLock sl (lock); layout = j; }
        void setState (const juce::String& j)  { const juce::ScopedLock sl (lock); state = j; }
        void setCatalog (const juce::String& j) { const juce::ScopedLock sl (lock); catalog = j; }

        int phones() const
        {
            const juce::ScopedLock sl (lock);
            const auto t = msNow();
            int n = 0;
            for (const auto& [addr, seen] : lastSeen) if (t - seen < 4000) ++n;
            return n;
        }

        static juce::String lanAddress()
        {
            juce::Array<juce::IPAddress> all;
            juce::IPAddress::findAllAddresses (all, false);
            juce::String fallback;
            for (const auto& a : all)
            {
                const auto s = a.toString();
                if (s.startsWith ("127.") || s.startsWith ("169.254.") || s == "0.0.0.0") continue;
                const auto b = s.upToFirstOccurrenceOf (".", false, false).getIntValue();
                const auto c = s.fromFirstOccurrenceOf (".", false, false).upToFirstOccurrenceOf (".", false, false).getIntValue();
                if (s.startsWith ("192.168.") || b == 10 || (b == 172 && c >= 16 && c <= 31)) return s;
                if (fallback.isEmpty()) fallback = s;
            }
            return fallback;
        }

    private:
        void run() override
        {
            while (! threadShouldExit())
            {
                std::unique_ptr<juce::StreamingSocket> client (listener.waitForNextConnection());
                if (client == nullptr)
                {
                    if (threadShouldExit()) break;
                    wait (50);
                    continue;
                }
                if (pool.getNumJobs() >= maxWaiting) continue;   // far too many at once: this one is just closed
                std::shared_ptr<juce::StreamingSocket> sock (client.release());
                pool.addJob ([this, sock]
                {
                    if (running.load()) handle (*sock);
                    sock->close();
                });
            }
        }

        static void respond (juce::StreamingSocket& s, int code, const char* type, const juce::String& body)
        {
            const char* reason = code == 200 ? "OK" : code == 403 ? "Forbidden" : code == 429 ? "Too Many Requests" : "Not Found";
            const auto utf8 = body.toRawUTF8();
            const auto len = (int) std::strlen (utf8);
            juce::String head;
            head << "HTTP/1.1 " << code << " " << reason << "\r\n"
                 << "Content-Type: " << type << "\r\n"
                 << "Content-Length: " << len << "\r\n"
                 << "Cache-Control: no-store\r\n"
                 << "X-Content-Type-Options: nosniff\r\n"
                 << "Connection: close\r\n\r\n";
            s.write (head.toRawUTF8(), (int) std::strlen (head.toRawUTF8()));
            if (len > 0) s.write (utf8, len);
        }

        void handle (juce::StreamingSocket& s)
        {
            std::string head;
            char buf[2048];
            const auto deadline = msNow() + 4000;
            while (head.find ("\r\n\r\n") == std::string::npos && head.size() < 8192 && msNow() < deadline && running.load())
            {
                if (s.waitUntilReady (true, 200) != 1) continue;
                const int n = s.read (buf, (int) sizeof (buf), false);
                if (n <= 0) break;
                head.append (buf, (size_t) n);
            }
            const auto headEnd = head.find ("\r\n\r\n");
            auto req = parseHttpRequest (head.substr (0, headEnd));
            if (! req.ok || (req.method != "GET" && ! (req.method == "POST" && req.path == "/api/save")))
            {
                respond (s, 404, "text/plain", "Not found");
                return;
            }
            if (req.method == "POST")
            {
                // the user's page from EDIT: a small JSON body (Content-Length, at most 32 KB)
                const auto low = juce::String (head.substr (0, headEnd)).toLowerCase();
                const int len = low.fromFirstOccurrenceOf ("content-length:", false, false).trim().getIntValue();
                if (headEnd == std::string::npos || len <= 0 || len > 32768) { respond (s, 404, "text/plain", "Not found"); return; }
                std::string body = head.substr (headEnd + 4);
                while ((int) body.size() < len && msNow() < deadline + 2000 && running.load())
                {
                    if (s.waitUntilReady (true, 200) != 1) continue;
                    const int n = s.read (buf, (int) sizeof (buf), false);
                    if (n <= 0) break;
                    body.append (buf, (size_t) n);
                }
                if ((int) body.size() < len) { respond (s, 404, "text/plain", "Not found"); return; }
                req.body = body.substr (0, (size_t) len);
            }

            if (req.path == "/" || req.path == "/index.html") { respond (s, 200, "text/html; charset=utf-8", pageHtml()); return; }
            if (req.path.rfind ("/api/", 0) != 0) { respond (s, 404, "text/plain", "Not found"); return; }

            {
                const juce::ScopedLock sl (lock);
                const auto t = msNow();
                if (t - badWindowStart > 60000) { badWindowStart = t; badTries = 0; }
                if (badTries > 30) { respond (s, 429, "text/plain", "Slow down"); return; }
                const auto it = req.query.find ("k");
                if (it == req.query.end() || ! sameSecret (it->second, key))
                {
                    ++badTries;
                    respond (s, 403, "text/plain", "Wrong key");
                    return;
                }
                lastSeen[s.getHostName()] = t;
            }

            auto arg = [&req] (const char* name) -> juce::String
            {
                const auto it = req.query.find (name);
                return it == req.query.end() ? juce::String() : juce::String::fromUTF8 (it->second.c_str());
            };

            if (req.path == "/api/layout") { juce::String j; { const juce::ScopedLock sl (lock); j = layout; } respond (s, 200, "application/json", j); return; }
            if (req.path == "/api/state")  { juce::String j; { const juce::ScopedLock sl (lock); j = state; }  respond (s, 200, "application/json", j); return; }
            if (req.path == "/api/catalog") { juce::String j; { const juce::ScopedLock sl (lock); j = catalog; } respond (s, 200, "application/json", j); return; }
            if (req.path == "/api/save")
            {
                if (req.method != "POST") { respond (s, 404, "text/plain", "Not found"); return; }
                const auto payload = juce::String::fromUTF8 (req.body.c_str(), (int) req.body.size());
                juce::MessageManager::callAsync ([this, a = alive, payload]
                {
                    if (a->load() && onCommand) onCommand ("save", {}, 0.0, payload);
                });
                respond (s, 200, "application/json", "{\"ok\":true}");
                return;
            }
            if (req.path == "/api/set" || req.path == "/api/cmd")
            {
                const auto action = req.path == "/api/set" ? juce::String ("set") : arg ("a");
                static const juce::StringArray allowed { "set", "act", "preset", "default", "reset" };
                if (! allowed.contains (action)) { respond (s, 404, "application/json", "{\"ok\":false}"); return; }
                const auto id = arg ("id").substring (0, 64);
                const double v = arg ("v").getDoubleValue();
                juce::MessageManager::callAsync ([this, a = alive, action, id, v]
                {
                    if (a->load() && onCommand) onCommand (action, id, v, {});
                });
                respond (s, 200, "application/json", "{\"ok\":true}");
                return;
            }
            respond (s, 404, "text/plain", "Not found");
        }

        juce::StreamingSocket listener;
        juce::ThreadPool pool { juce::ThreadPoolOptions{}.withThreadName ("SWTD phone remote").withNumberOfThreads (workers) };
        std::atomic<bool> running { false };
        std::atomic<int> boundPort { 0 };
        std::string key;
        std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
        juce::CriticalSection lock;
        juce::String layout { "{}" }, state { "{}" }, catalog { "[]" };
        std::map<juce::String, juce::int64> lastSeen;
        int badTries = 0;
        juce::int64 badWindowStart = 0;
    };

    // =============================================================================================
    // Remote

    static const char* kindName (Kind k)
    {
        switch (k)
        {
            case Kind::knob:    return "knob";
            case Kind::fader:   return "fader";
            case Kind::hfader:  return "hfader";
            case Kind::toggle:  return "toggle";
            case Kind::choice:  return "choice";
            case Kind::trigger: return "trigger";
            case Kind::pad:     return "pad";
            case Kind::hold:    return "hold";
        }
        return "knob";
    }

    static bool kindFromName (const juce::String& n, Kind& k)
    {
        for (auto c : { Kind::knob, Kind::fader, Kind::hfader, Kind::toggle, Kind::choice, Kind::trigger, Kind::pad, Kind::hold })
            if (n == kindName (c)) { k = c; return true; }
        return false;
    }

    static std::vector<Kind> kindsFor (Kind k)
    {
        // which other control types make sense for the same thing
        switch (k)
        {
            case Kind::knob: case Kind::fader: case Kind::hfader:
            {
                std::vector<Kind> v { k };
                for (auto o : { Kind::knob, Kind::fader, Kind::hfader }) if (o != k) v.push_back (o);
                return v;
            }
            case Kind::trigger: return { Kind::trigger, Kind::pad };
            case Kind::pad:     return { Kind::pad, Kind::trigger };
            case Kind::toggle: case Kind::choice: case Kind::hold: break;
        }
        return { k };
    }

   #if SWTD_REMOTE_PARAMS
    // the list of steps of a stepped parameter (empty: continuous), and the types the user may pick for it
    static void describeParam (juce::RangedAudioParameter& p, juce::StringArray& steps, std::vector<Kind>& kinds)
    {
        steps.clear();
        if (auto* ch = dynamic_cast<juce::AudioParameterChoice*> (&p)) steps = ch->choices;
        else if (const int n = p.getNumSteps(); n >= 2 && n <= 128
                 && (p.isDiscrete() || dynamic_cast<juce::AudioParameterInt*> (&p) != nullptr || n <= 24))
            for (int i = 0; i < n; ++i) steps.add (p.getText ((float) i / (float) (n - 1), 24));
        if (steps.size() < 2) { steps.clear(); kinds = { Kind::knob, Kind::fader, Kind::hfader }; return; }
        if (steps.size() == 2 || dynamic_cast<juce::AudioParameterBool*> (&p) != nullptr)
            kinds = { Kind::toggle, Kind::choice };
        else if (steps.size() <= 24)
            kinds = { Kind::choice, Kind::knob, Kind::fader, Kind::hfader };
        else
            kinds = { Kind::knob, Kind::fader, Kind::hfader, Kind::choice };   // a long list: a knob first
    }
   #endif

    Remote::Remote (juce::String p, juce::Colour a, juce::AudioProcessor* proc)
        : product (std::move (p)), accent (a), processor (proc) {}

    Remote::~Remote()
    {
        alive->store (false);
        stopTimer();
        if (server != nullptr) server->stop();
    }

    void Remote::addParam (const juce::String& paramId, const juce::String& label, const juce::String& group, Kind kind)
    {
       #if ! SWTD_REMOTE_PARAMS
        juce::ignoreUnused (paramId, label, group, kind);
        jassertfalse;   // parameters need juce_audio_processors
       #else
        juce::RangedAudioParameter* found = nullptr;
        if (processor != nullptr)
            for (auto* p : processor->getParameters())
                if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
                    if (r->getParameterID() == paramId) { found = r; break; }
        jassert (found != nullptr);   // a parameter id that does not exist
        if (found == nullptr) { missing.add (paramId); return; }

        Control c;
        c.id = paramId; c.label = label; c.group = group; c.kind = kind; c.param = found;
        c.defaultValue = found->getDefaultValue();
        describeParam (*found, c.steps, c.kinds);
        if (kind == Kind::choice)
        {
            c.options = c.steps;
            if (auto* ch = dynamic_cast<juce::AudioParameterChoice*> (found)) c.options = ch->choices;
            else if (const int n = found->getNumSteps(); c.options.isEmpty() && n >= 2 && n <= 128)
                for (int i = 0; i < n; ++i)
                    c.options.add (found->getText ((float) i / (float) (n - 1), 24));
            if (c.options.size() < 2) c.kind = Kind::knob;   // not a list after all (a continuous parameter)
            else if (c.steps.isEmpty()) { c.steps = c.options; c.kinds = { Kind::choice, Kind::knob, Kind::fader, Kind::hfader }; }
        }
        if (std::find (c.kinds.begin(), c.kinds.end(), c.kind) == c.kinds.end()) c.kinds.insert (c.kinds.begin(), c.kind);
        groups.addIfNotAlreadyThere (group);
        controls.push_back (std::move (c));
       #endif
    }

    void Remote::addAction (const juce::String& id, const juce::String& label, const juce::String& group,
                            std::function<void()> action, Kind kind)
    {
        Control c;
        c.id = id; c.label = label; c.group = group; c.kind = kind; c.action = std::move (action);
        c.kinds = kindsFor (kind);
        groups.addIfNotAlreadyThere (group);
        controls.push_back (std::move (c));
    }

    void Remote::addValue (const juce::String& id, const juce::String& label, const juce::String& group, Kind kind,
                           std::function<float()> get, std::function<void (float)> set,
                           std::function<juce::String()> text, juce::StringArray options, float defaultValue)
    {
        Control c;
        c.id = id; c.label = label; c.group = group; c.kind = kind;
        c.get = std::move (get); c.set = std::move (set); c.text = std::move (text);
        c.options = std::move (options); c.defaultValue = defaultValue;
        c.kinds = kindsFor (kind);
        groups.addIfNotAlreadyThere (group);
        controls.push_back (std::move (c));
    }

    void Remote::setLitGetter (const juce::String& id, std::function<bool()> lit)
    {
        if (auto* c = find (id)) c->lit = std::move (lit);
    }

    void Remote::setPresetHooks (std::function<void (int)> step, std::function<juce::String()> name)
    {
        presetStep = std::move (step);
        presetName = std::move (name);
    }

    void Remote::setOptions (const juce::String& id, const juce::StringArray& options)
    {
        auto* c = find (id);
        if (c == nullptr || c->options == options) return;
        c->options = options;
        ++layoutVersion;
        if (server != nullptr) server->setLayout (layoutJson());
    }

    void Remote::setStatusGetter (std::function<juce::String()> s) { status = std::move (s); }

    Remote::Control* Remote::find (const juce::String& id)
    {
        for (auto& c : controls) if (c.id == id) return &c;
        return nullptr;
    }

    int Remote::indexOf (const juce::String& id) const
    {
        for (size_t i = 0; i < controls.size(); ++i) if (controls[i].id == id) return (int) i;
        return -1;
    }

    // ---------------------------------------------------------------------------------------------
    // the user's own page

    void Remote::prepare()
    {
        if (prepared) return;
        prepared = true;
       #if SWTD_REMOTE_PARAMS
        // every other automatable parameter can be added on the phone (EDIT), under its own section name
        if (processor != nullptr)
        {
            const auto& tree = processor->getParameterTree();
            for (auto* p : processor->getParameters())
            {
                auto* r = dynamic_cast<juce::RangedAudioParameter*> (p);
                if (r == nullptr || ! r->isAutomatable() || r->isMetaParameter() || indexOf (r->getParameterID()) >= 0) continue;
                Control c;
                c.id = r->getParameterID();
                c.label = r->getName (24).toUpperCase();
                const auto path = tree.getGroupsForParameter (r);
                c.group = path.isEmpty() ? juce::String ("MORE") : path.getFirst()->getName().toUpperCase();
                c.param = r;
                c.extra = true;
                c.defaultValue = r->getDefaultValue();
                describeParam (*r, c.steps, c.kinds);
                c.kind = c.kinds.front();
                if (c.kind == Kind::choice) c.options = c.steps;
                controls.push_back (std::move (c));
            }
            // no sections in the plugin: sort the rest by the start of the name ("OSC 2 WAVE" -> OSC 2), small heaps -> MORE
            auto section = [] (const juce::String& label)
            {
                auto w = juce::StringArray::fromTokens (label, " ", "");
                if (w.size() < 2) return juce::String();
                if (w.size() > 2 && w[1].containsOnly ("0123456789")) return w[0] + " " + w[1];
                return w[0];
            };
            std::map<juce::String, int> count;
            for (auto& c : controls) if (c.extra && c.group == "MORE") ++count[section (c.label)];
            for (auto& c : controls)
                if (c.extra && c.group == "MORE")
                    if (const auto sec = section (c.label); sec.isNotEmpty() && count[sec] >= 3) c.group = sec;
        }
       #endif
        const auto saved = settings().getValue ("layout");
        if (saved.isNotEmpty() && ! applyLayout (saved)) { settings().removeValue ("layout"); settings().saveIfNeeded(); }
        layoutChanged();
    }

    std::vector<Remote::Page> Remote::pages() const
    {
        if (! custom.empty()) return custom;
        std::vector<Page> out;
        for (const auto& g : groups)
        {
            Page pg { g, {} };
            for (size_t i = 0; i < controls.size(); ++i)
                if (! controls[i].extra && controls[i].group == g) pg.items.push_back ({ (int) i, controls[i].kind, controls[i].label });
            out.push_back (std::move (pg));
        }
        return out;
    }

    void Remote::layoutChanged()
    {
        ++layoutVersion;
        shown.clear();
        for (const auto& pg : pages())
            for (const auto& it : pg.items) shown.push_back (it.index);
        if (server != nullptr)
        {
            server->setLayout (layoutJson());
            server->setCatalog (catalogJson());
            server->setState (stateJson());
        }
    }

    static juce::String cleanText (const juce::String& s, int maxLen)
    {
        return s.removeCharacters ("\r\n\t").trim().substring (0, maxLen).trim();
    }

    bool Remote::applyLayout (const juce::String& json)
    {
        // {"groups":[{"title":"LIVE","items":[["cutoff","fader","CUT"], ...]}, ...]}
        const auto v = juce::JSON::parse (json);
        const auto* gs = v.getProperty ("groups", {}).getArray();
        if (gs == nullptr) return false;
        std::vector<Page> out;
        std::vector<bool> used (controls.size(), false);
        int total = 0;
        for (const auto& g : *gs)
        {
            if (out.size() >= 16) break;
            Page pg;
            pg.title = cleanText (g.getProperty ("title", {}).toString(), 20).toUpperCase();
            if (pg.title.isEmpty()) pg.title = "PAGE " + juce::String ((int) out.size() + 1);
            if (const auto* items = g.getProperty ("items", {}).getArray())
                for (const auto& it : *items)
                {
                    const auto* a = it.getArray();
                    if (a == nullptr || a->size() < 2 || pg.items.size() >= 64) continue;
                    const int idx = indexOf (a->getReference (0).toString());
                    Kind k;
                    if (idx < 0 || used[(size_t) idx] || ! kindFromName (a->getReference (1).toString(), k)) continue;
                    const auto& c = controls[(size_t) idx];
                    if (std::find (c.kinds.begin(), c.kinds.end(), k) == c.kinds.end()) continue;
                    auto label = a->size() > 2 ? cleanText (a->getReference (2).toString(), 24) : juce::String();
                    if (label.isEmpty()) label = c.label;
                    used[(size_t) idx] = true;
                    pg.items.push_back ({ idx, k, label });
                    ++total;
                }
            out.push_back (std::move (pg));
        }
        if (total == 0) return false;

        // store it the same tidy way it was read
        juce::String j ("{\"groups\":[");
        for (size_t gi = 0; gi < out.size(); ++gi)
        {
            j << (gi > 0 ? "," : "") << "{\"title\":" << jsonString (out[gi].title) << ",\"items\":[";
            for (size_t i = 0; i < out[gi].items.size(); ++i)
            {
                const auto& it = out[gi].items[i];
                j << (i > 0 ? "," : "") << "[" << jsonString (controls[(size_t) it.index].id) << ",\"" << kindName (it.kind)
                  << "\"," << jsonString (it.label) << "]";
            }
            j << "]}";
        }
        j << "]}";
        custom = std::move (out);
        settings().setValue ("layout", j);
        settings().saveIfNeeded();
        if (prepared) layoutChanged();
        return true;
    }

    void Remote::resetLayout()
    {
        custom.clear();
        settings().removeValue ("layout");
        settings().saveIfNeeded();
        layoutChanged();
    }

    juce::String Remote::catalogJson() const
    {
        // everything the user can put on the page: [{"id","label","group","kinds":[...]}, ...]
        juce::String j ("[");
        for (size_t i = 0; i < controls.size(); ++i)
        {
            const auto& c = controls[i];
            j << (i > 0 ? "," : "") << "{\"id\":" << jsonString (c.id) << ",\"label\":" << jsonString (c.label)
              << ",\"group\":" << jsonString (c.group) << ",\"extra\":" << (c.extra ? "true" : "false") << ",\"kinds\":[";
            for (size_t k = 0; k < c.kinds.size(); ++k) j << (k > 0 ? "," : "") << "\"" << kindName (c.kinds[k]) << "\"";
            j << "]}";
        }
        return j << "]";
    }

    juce::PropertiesFile& Remote::settings()
    {
        if (props == nullptr)
        {
            juce::PropertiesFile::Options o;
            o.applicationName = product.retainCharacters ("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_ ")
                                       .trim().replaceCharacter (' ', '-') + "-phone-remote";
           #if JUCE_LINUX || JUCE_BSD
            o.folderName = ".config/swtdr34mz";     // not a visible folder in the home directory
           #else
            o.folderName = "swtdr34mz";
           #endif
            o.filenameSuffix = ".settings";
            o.osxLibrarySubFolder = "Application Support";
            props = std::make_unique<juce::PropertiesFile> (o);
        }
        return *props;
    }

    int Remote::basePort() const
    {
        // each product its own block of 16 ports between 47100 and 48700, so plugins rarely meet
        const auto h = (juce::uint32) product.toUpperCase().hashCode();
        return 47100 + (int) (h % 100u) * 16;
    }

    static juce::String makeKey()
    {
        juce::Random r (juce::Time::getHighResolutionTicks() ^ (juce::int64) juce::Time::currentTimeMillis());
        juce::String k;
        for (int i = 0; i < 6; ++i) k << juce::String (r.nextInt (10));
        return k;
    }

    void Remote::start()
    {
        // for the build checks: SWTD_REMOTE_DUMP=<file> writes what the phone would get (and ids that were not found)
        if (const auto dump = juce::SystemStats::getEnvironmentVariable ("SWTD_REMOTE_DUMP", {}); dump.isNotEmpty())
        {
            prepare();
            juce::File (dump).replaceWithText (layoutJson() + "\nMISSING:" + missing.joinIntoString (",") + "\nSTATE:" + stateJson()
                                               + "\nCATALOG:" + catalogJson() + "\n");
        }
        if (settings().getBoolValue ("enabled", false)) setEnabled (true);
    }

    bool Remote::isEnabled() const { return server != nullptr && server->isRunning(); }

    bool Remote::setEnabled (bool on)
    {
        auto& s = settings();
        if (! on)
        {
            if (server != nullptr) server->stop();
            stopTimer();
           #if SWTD_REMOTE_PARAMS
            for (auto& c : controls)
                if (c.gestureMs != 0) { c.param->endChangeGesture(); c.gestureMs = 0; }
           #endif
            s.setValue ("enabled", false);
            s.saveIfNeeded();
            if (onChange) onChange();
            return true;
        }
        if (isEnabled()) return true;
        prepare();

        auto key = s.getValue ("key");
        if (key.length() != 6) { key = makeKey(); s.setValue ("key", key); }

        if (server == nullptr)
        {
            server = std::make_unique<Server>();
            server->onCommand = [this] (juce::String a, juce::String id, double v, juce::String payload)
            {
                if (a == "save") applyLayout (payload);
                else command (a, id, v);
            };
        }
        server->setLayout (layoutJson());
        server->setCatalog (catalogJson());
        server->setState (stateJson());
        const bool ok = server->start (basePort(), 16, key);
        if (ok) startTimerHz (12);
        s.setValue ("enabled", ok);
        s.saveIfNeeded();
        if (onChange) onChange();
        return ok;
    }

    void Remote::newKey()
    {
        settings().setValue ("key", makeKey());
        settings().saveIfNeeded();
        if (isEnabled()) { server->stop(); server.reset(); setEnabled (true); }
        else if (onChange) onChange();
    }

    juce::String Remote::url() const
    {
        if (! isEnabled()) return {};
        const auto a = Server::lanAddress();
        if (a.isEmpty()) return {};
        return "http://" + a + ":" + juce::String (server->port()) + "/?k="
               + const_cast<Remote*> (this)->settings().getValue ("key");
    }

    int Remote::connectedPhones() const { return isEnabled() ? server->phones() : 0; }

    juce::String Remote::layoutJson() const
    {
       #if SWTD_REMOTE_PARAMS
        const bool presets = presetStep != nullptr || (processor != nullptr && processor->getNumPrograms() > 1);
       #else
        const bool presets = presetStep != nullptr;
       #endif
        juce::String j;
        j << "{\"lv\":" << layoutVersion << ",\"name\":" << jsonString (product)
          << ",\"accent\":" << jsonString ("#" + accent.toDisplayString (false))
          << ",\"presets\":" << (presets ? "true" : "false")
          << ",\"custom\":" << (custom.empty() ? "false" : "true")
          << ",\"groups\":[";
        const auto pgs = pages();
        for (size_t gi = 0; gi < pgs.size(); ++gi)
        {
            if (gi > 0) j << ",";
            j << "{\"title\":" << jsonString (pgs[gi].title) << ",\"controls\":[";
            for (size_t i = 0; i < pgs[gi].items.size(); ++i)
            {
                const auto& it = pgs[gi].items[i];
                const auto& c = controls[(size_t) it.index];
                if (i > 0) j << ",";
                j << "{\"id\":" << jsonString (c.id) << ",\"label\":" << jsonString (it.label)
                  << ",\"kind\":\"" << kindName (it.kind) << "\",\"def\":" << juce::String (c.defaultValue, 4);
                // a list for a choice; the two end names of a crossfader (e.g. the scenes)
                const auto& opts = it.kind == Kind::choice ? (c.options.size() >= 2 ? c.options : c.steps)
                                 : (it.kind == Kind::hfader && c.steps.isEmpty() ? c.options : juce::StringArray());
                if (! opts.isEmpty())
                {
                    j << ",\"options\":[";
                    for (int k = 0; k < opts.size(); ++k) j << (k > 0 ? "," : "") << jsonString (opts[k]);
                    j << "]";
                }
                j << "}";
            }
            j << "]}";
        }
        return j << "]}";
    }

    juce::String Remote::stateJson()
    {
        juce::String j ("{\"v\":{");
        bool first = true;
        if (! prepared) for (size_t i = 0; i < controls.size(); ++i) shown.push_back ((int) i);
        for (const int index : shown)
        {
            auto& c = controls[(size_t) index];
            float v = 0.0f;
            juce::String text;
           #if SWTD_REMOTE_PARAMS
            if (c.param != nullptr)
            {
                v = c.param->getValue();
                text = c.param->getCurrentValueAsText().trim();
                if (text.containsOnly ("-0123456789.") && text.containsChar ('.'))   // a bare number: not 20000.0000000
                {
                    const double d = text.getDoubleValue(), a = std::abs (d);
                    text = juce::String (d, a >= 100.0 ? 0 : a >= 10.0 ? 1 : 2);
                }
            }
            else
           #endif
            if (c.get) { v = c.get(); if (c.text) text = c.text(); }
            else if (c.lit) v = c.lit() ? 1.0f : 0.0f;
            if (! first) j << ",";
            first = false;
            j << jsonString (c.id) << ":[" << juce::String (v, 4) << "," << jsonString (text);
            if (c.lit) j << "," << (c.lit() ? 1 : 0);
            j << "]";
        }
        j << "}";
        juce::String pn;
        if (presetName) pn = presetName();
       #if SWTD_REMOTE_PARAMS
        else if (processor != nullptr && processor->getNumPrograms() > 1) pn = processor->getProgramName (processor->getCurrentProgram());
       #endif
        j << ",\"preset\":" << jsonString (pn);
        j << ",\"status\":" << jsonString (status ? status() : juce::String());
        j << ",\"lv\":" << layoutVersion;
        return j << "}";
    }

    void Remote::command (const juce::String& action, const juce::String& id, double value)
    {
        if (action == "preset")
        {
            const int d = value < 0 ? -1 : 1;
            if (presetStep) presetStep (d);
           #if SWTD_REMOTE_PARAMS
            else if (processor != nullptr && processor->getNumPrograms() > 1)
            {
                const int n = processor->getNumPrograms();
                processor->setCurrentProgram ((processor->getCurrentProgram() + d + n) % n);
            }
           #endif
            return;
        }
        if (action == "reset") { resetLayout(); return; }
        auto* c = find (id);
        if (c == nullptr) return;
        if (action == "act") { if (c->action) c->action(); return; }

        float v = (float) juce::jlimit (0.0, 1.0, value);
        if (action == "default") v = c->defaultValue;
       #if SWTD_REMOTE_PARAMS
        if (c->param != nullptr)
        {
            if (! c->steps.isEmpty() && action != "default")
                v = c->param->convertTo0to1 (c->param->convertFrom0to1 (v));   // snap to a step
            if (c->gestureMs == 0) c->param->beginChangeGesture();
            c->gestureMs = (int) msNow();
            c->param->setValueNotifyingHost (v);
        }
        else
       #endif
        if (c->set) c->set (v);
    }

    void Remote::timerCallback()
    {
        const auto t = (int) msNow();
       #if SWTD_REMOTE_PARAMS
        for (auto& c : controls)
            if (c.gestureMs != 0 && t - c.gestureMs > 400) { c.param->endChangeGesture(); c.gestureMs = 0; }
       #else
        juce::ignoreUnused (t);
       #endif
        if (server != nullptr && server->isRunning()) server->setState (stateJson());
        const int ph = connectedPhones();
        if (ph != lastPhones) { lastPhones = ph; if (onChange) onChange(); }
    }

    // =============================================================================================
    // QR view

    void QrView::setText (const juce::String& t)
    {
        if (t == text) return;
        text = t;
        modules.clear();
        if (text.isNotEmpty())
        {
            try
            {
                const auto qr = qrcodegen::QrCode::encodeText (text.toRawUTF8(), qrcodegen::QrCode::Ecc::MEDIUM);
                const int n = qr.getSize();
                modules.assign ((size_t) n, std::vector<bool> ((size_t) n, false));
                for (int y = 0; y < n; ++y)
                    for (int x = 0; x < n; ++x)
                        modules[(size_t) y][(size_t) x] = qr.getModule (x, y);
            }
            catch (...) { modules.clear(); }
        }
        repaint();
    }

    void QrView::paint (juce::Graphics& g)
    {
        auto r = getLocalBounds().toFloat();
        const float side = juce::jmin (r.getWidth(), r.getHeight());
        auto card = r.withSizeKeepingCentre (side, side);
        if (modules.empty())
        {
            g.setColour (juce::Colour (0xff101214));
            g.fillRoundedRectangle (card, 6.0f);
            g.setColour (juce::Colour (0xff2a2e33));
            g.drawRoundedRectangle (card.reduced (0.5f), 6.0f, 1.0f);
            g.setColour (juce::Colour (0xff7d858d));
            g.setFont (juce::FontOptions (13.0f));
            g.drawFittedText ("Switch the remote on to get the QR code", card.reduced (14).toNearestInt(), juce::Justification::centred, 3);
            return;
        }
        g.setColour (juce::Colour (0xffeef0f2));
        g.fillRoundedRectangle (card, 6.0f);
        const int n = (int) modules.size();
        const float quiet = 2.5f;
        const float m = side / ((float) n + 2.0f * quiet);
        g.setColour (juce::Colour (0xff0a0b0c));
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
                if (modules[(size_t) y][(size_t) x])
                    g.fillRect (juce::Rectangle<float> (card.getX() + (quiet + (float) x) * m, card.getY() + (quiet + (float) y) * m, m + 0.4f, m + 0.4f));
    }

    // =============================================================================================
    // Editor parts: the button and the panel

    namespace
    {
        const juce::Colour panelBg (0xff0e1012), panelLine (0xff262a2f), panelText (0xffe4e8ec), panelDim (0xff8a929a);

        class Panel : public juce::Component, private juce::Timer
        {
        public:
            Panel (Remote& r, std::shared_ptr<std::atomic<bool>> a, juce::Colour acc) : remote (r), alive (std::move (a)), accent (acc)
            {
                onOff.setClickingTogglesState (true);
                onOff.onClick = [this]
                {
                    if (! alive->load()) return;
                    const bool want = onOff.getToggleState();
                    if (! remote.setEnabled (want)) failed = true;
                    refresh();
                };
                addAndMakeVisible (onOff);
                fresh.setButtonText ("New link");
                fresh.setTooltip ("Old QR codes stop working");
                fresh.onClick = [this] { if (alive->load()) { remote.newKey(); refresh(); } };
                addAndMakeVisible (fresh);
                for (auto* b : { &onOff, &fresh })
                {
                    b->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1a1d21));
                    b->setColour (juce::TextButton::buttonOnColourId, accent);
                    b->setColour (juce::TextButton::textColourOffId, panelText);
                    b->setColour (juce::TextButton::textColourOnId, juce::Colours::black);
                    b->setColour (juce::ComboBox::outlineColourId, panelLine);
                }
                addAndMakeVisible (qr);
                setSize (330, 470);
                refresh();
                startTimerHz (2);
            }

            void paint (juce::Graphics& g) override
            {
                g.fillAll (panelBg);
                if (! alive->load()) return;
                auto r = getLocalBounds().reduced (18);
                g.setColour (panelText);
                g.setFont (juce::FontOptions (17.0f, juce::Font::bold));
                g.drawText ("PHONE REMOTE", r.removeFromTop (24), juce::Justification::centredLeft);
                g.setColour (panelDim);
                g.setFont (juce::FontOptions (13.0f));
                g.drawFittedText ("Phone and computer in the same Wi-Fi: scan the code with the camera. Nothing to install.",
                                  r.removeFromTop (38), juce::Justification::topLeft, 2);

                auto bottom = getLocalBounds().reduced (18).removeFromBottom (92);
                g.setColour (remote.isEnabled() ? panelText : panelDim);
                g.setFont (juce::FontOptions (13.5f, juce::Font::bold));
                const auto u = remote.url();
                const int phones = remote.connectedPhones();
                juce::String line1 = failed && ! remote.isEnabled() ? juce::String ("No free network port - try again")
                                   : u.isNotEmpty() ? u.fromFirstOccurrenceOf ("http://", false, false)
                                   : remote.isEnabled() ? juce::String ("No Wi-Fi / network found") : juce::String ("Off");
                g.drawText (line1, bottom.removeFromTop (20), juce::Justification::centredLeft);
                g.setFont (juce::FontOptions (13.0f));
                g.setColour (phones > 0 ? accent : panelDim);
                g.drawText (phones == 1 ? juce::String ("1 phone connected") : juce::String (phones) + " phones connected",
                            bottom.removeFromTop (18), juce::Justification::centredLeft);
                g.setColour (panelDim);
                g.setFont (juce::FontOptions (12.0f));
                g.drawFittedText ("The first time, Windows and the phone ask about network access: allow it (private networks).",
                                  bottom.removeFromTop (34), juce::Justification::topLeft, 2);
            }

            void resized() override
            {
                auto r = getLocalBounds().reduced (18);
                r.removeFromTop (24 + 38 + 6);
                auto row = r.removeFromTop (34);
                onOff.setBounds (row.removeFromLeft (150));
                row.removeFromLeft (10);
                fresh.setBounds (row);
                r.removeFromTop (12);
                r.removeFromBottom (96);
                qr.setBounds (r);
            }

        private:
            void timerCallback() override { refresh(); }
            void refresh()
            {
                if (! alive->load()) return;
                const bool on = remote.isEnabled();
                onOff.setToggleState (on, juce::dontSendNotification);
                onOff.setButtonText (on ? "ON" : "SWITCH ON");
                fresh.setEnabled (true);
                qr.setText (remote.url());
                repaint();
            }

            Remote& remote;
            std::shared_ptr<std::atomic<bool>> alive;
            juce::Colour accent;
            juce::TextButton onOff, fresh;
            QrView qr;
            bool failed = false;
        };

        class PhoneButton : public juce::Component, private juce::Timer, public juce::SettableTooltipClient
        {
        public:
            PhoneButton (Remote& r, std::shared_ptr<std::atomic<bool>> a, juce::Colour t, juce::Colour f, juce::Colour acc,
                         Remote::Style st, juce::Font fo)
                : remote (r), alive (std::move (a)), text (t), fill (f), accent (acc), style (st), font (fo),
                  useFont (fo.getHeight() >= 4.0f)
            {
                setTooltip ("Phone remote: control this plugin from your phone over Wi-Fi");
                setMouseCursor (juce::MouseCursor::PointingHandCursor);
                startTimerHz (2);
            }

            void paint (juce::Graphics& g) override
            {
                const bool lit = alive->load() && remote.isEnabled();
                if (style == Remote::Style::lamp)
                {
                    auto r = getLocalBounds().toFloat();
                    const float d = juce::jmin (12.0f, r.getHeight() * 0.55f);
                    auto sq = juce::Rectangle<float> (r.getX(), r.getCentreY() - d * 0.5f, d, d);
                    g.setColour (lit ? accent : fill);
                    g.fillRect (sq);
                    g.setColour (hover ? text.brighter (0.4f) : text);
                    g.setFont (useFont ? font : juce::Font (juce::FontOptions (r.getHeight() * 0.8f, juce::Font::bold)));
                    g.drawFittedText ("PHONE", r.withTrimmedLeft (d + d * 0.67f).toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
                    return;
                }
                if (style == Remote::Style::flat)
                {
                    auto r = getLocalBounds().toFloat().reduced (0.5f);
                    const float rad = juce::jmin (5.0f, r.getHeight() * 0.25f);
                    g.setColour (fill.brighter (hover ? 0.12f : 0.0f));
                    g.fillRoundedRectangle (r, rad);
                    g.setColour (text.withAlpha (0.18f));
                    g.drawRoundedRectangle (r, rad, 1.0f);
                    const float d = juce::jlimit (5.0f, 8.0f, r.getHeight() * 0.24f);
                    auto led = juce::Rectangle<float> (d, d).withCentre ({ r.getX() + r.getHeight() * 0.5f, r.getCentreY() });
                    g.setColour (lit ? accent : text.withAlpha (0.22f));
                    g.fillEllipse (led);
                    g.setColour (text);
                    g.setFont (useFont ? font : juce::Font (juce::FontOptions (juce::jlimit (10.0f, 14.0f, r.getHeight() * 0.42f), juce::Font::bold)
                                                                                .withKerningFactor (0.1f)));
                    g.drawFittedText ("PHONE", r.withTrimmedLeft (r.getHeight() * 0.8f).withTrimmedRight (4).toNearestInt(), juce::Justification::centred, 1, 0.7f);
                    return;
                }
                // a small hardware key: a soft shadow under it, a moulded face lit from above, an LED
                auto r = getLocalBounds().toFloat().reduced (1.5f, 2.0f).withTrimmedBottom (0.5f);
                const float rad = juce::jmin (3.5f, r.getHeight() * 0.22f);
                g.setColour (juce::Colours::black.withAlpha (0.45f));
                g.fillRoundedRectangle (r.translated (0.0f, 1.6f).expanded (0.6f), rad + 0.6f);
                const auto face = fill.brighter (hover ? 0.10f : 0.0f);
                g.setGradientFill (juce::ColourGradient (face.brighter (0.18f), r.getX(), r.getY(),
                                                         face.darker (0.35f), r.getX(), r.getBottom(), false));
                g.fillRoundedRectangle (r, rad);
                g.setColour (juce::Colours::white.withAlpha (0.10f));      // the lit top edge
                g.drawLine (r.getX() + rad, r.getY() + 0.8f, r.getRight() - rad, r.getY() + 0.8f, 1.0f);
                g.setColour (juce::Colours::black.withAlpha (0.55f));
                g.drawRoundedRectangle (r, rad, 1.0f);
                const bool on = alive->load() && remote.isEnabled();
                const float d = juce::jlimit (4.0f, 7.0f, r.getHeight() * 0.27f);
                auto led = juce::Rectangle<float> (d, d).withCentre ({ r.getX() + r.getHeight() * 0.5f + 1.0f, r.getCentreY() });
                if (on)
                {
                    g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.45f), led.getCentreX(), led.getCentreY(),
                                                             accent.withAlpha (0.0f), led.getCentreX() + d * 1.6f, led.getCentreY(), true));
                    g.fillEllipse (led.expanded (d * 1.1f));
                }
                g.setColour (on ? accent : juce::Colour (0xff050505));
                g.fillEllipse (led);
                g.setColour (on ? juce::Colours::white.withAlpha (0.6f) : juce::Colours::white.withAlpha (0.08f));
                g.fillEllipse (led.reduced (d * 0.3f).translated (-d * 0.12f, -d * 0.12f));
                g.setColour (text.withAlpha (hover ? 1.0f : 0.88f));
                g.setFont (useFont ? font : juce::Font (juce::FontOptions (juce::jlimit (10.0f, 15.0f, r.getHeight() * 0.5f), juce::Font::bold)
                                                                            .withKerningFactor (0.08f)));
                g.drawFittedText ("PHONE", r.withTrimmedLeft (r.getHeight() * 0.8f + 2.0f).withTrimmedRight (3).toNearestInt(), juce::Justification::centred, 1, 0.7f);
            }

            void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
            void mouseExit (const juce::MouseEvent&) override  { hover = false; repaint(); }
            void mouseUp (const juce::MouseEvent& e) override
            {
                if (alive->load() && e.mouseWasClicked()) remote.showPanel (*this);
            }

        private:
            void timerCallback() override
            {
                const bool on = alive->load() && remote.isEnabled();
                if (on != wasOn) { wasOn = on; repaint(); }
            }
            Remote& remote;
            std::shared_ptr<std::atomic<bool>> alive;
            juce::Colour text, fill, accent;
            Remote::Style style;
            juce::Font font;
            bool useFont;
            bool hover = false, wasOn = false;
        };
    }

    std::unique_ptr<juce::Component> Remote::makeButton (juce::Colour t, juce::Colour f, Style st, juce::Font fo)
    {
        return std::make_unique<PhoneButton> (*this, alive, t, f, accent, st, fo);
    }

    void Remote::showPanel (juce::Component& parent, juce::Rectangle<int> area)
    {
        auto panel = std::make_unique<Panel> (*this, alive, accent);
        auto* top = parent.getTopLevelComponent();
        juce::CallOutBox::launchAsynchronously (std::move (panel), top->getLocalArea (&parent, area), top);
    }

    void Remote::showPanel (juce::Component& anchor)
    {
        auto panel = std::make_unique<Panel> (*this, alive, accent);
        auto* top = anchor.getTopLevelComponent();
        juce::CallOutBox::launchAsynchronously (std::move (panel), top->getLocalArea (&anchor, anchor.getLocalBounds()), top);
    }
}
