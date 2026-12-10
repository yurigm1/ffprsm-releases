// SPDX-License-Identifier: MIT
// FRAMEWORK TEST (shared, synced): the write engine (override / append / delete / restore with every failure injected),
// backups, modded zips, history records, config, diagnostics and the upload pieces. It knows nothing about the game: the
// fixture files come from the project's own JKSV export (tests/fixtures/saves/*.zip) and the only game knowledge it needs
// comes from the contract (ffsm/game.h) and two test hooks (tests/game_test_hooks.h, implemented in game/tests/).
// Usage: test_framework FIXTURE_DIR
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "ffsm/apply.h"
#include "ffsm/base64.h"
#include "ffsm/changes.h"
#include "ffsm/config.h"
#include "ffsm/diag.h"
#include "ffsm/game.h"
#include "ffsm/github.h"
#include "ffsm/history.h"
#include "ffsm/manage.h"
#include "ffsm/modded.h"
#include "ffsm/project.h"
#include "ffsm/relay.h"
#include "ffsm/zip.h"
#include "ffsm/zip_read.h"
#include "game_test_hooks.h"
#include "test_util.h"

using namespace ffsm;

static void mkdir_build_host() { int rc = std::system("mkdir -p build-host"); (void)rc; }

// A fake save device: writes/removals are journaled and only become permanent on commit (like the real one).
struct FakeSave {
    std::map<std::string, std::vector<uint8_t>> files;   // permanent state
    std::map<std::string, std::vector<uint8_t>> journal; // pending writes
    std::vector<std::string> removed;                    // pending removals
    std::map<std::string, std::vector<uint8_t>> sd;      // backup files on the SD card
    bool fail_write = false, corrupt_after_write = false, fail_commit = false, fail_backup = false, free_known = true;
    int commits = 0, writes = 0;
    int64_t free_bytes = 1 << 20;

    FileList view() const {
        std::map<std::string, std::vector<uint8_t>> m = files;
        for (auto& j : journal) m[j.first] = j.second;
        for (auto& r : removed) m.erase(r);
        return FileList(m.begin(), m.end());
    }
    SaveIo io() {
        SaveIo o;
        o.read_all = [this](FileList& out) { out = view(); return true; };
        o.write = [this](const std::string& n, const std::vector<uint8_t>& d, std::string& e) {
            if (fail_write) { e = "injected"; return false; }
            ++writes;
            journal[n] = d;
            if (corrupt_after_write) journal[n][0] ^= 0xFF;
            return true;
        };
        o.remove = [this](const std::string& n, std::string&) { removed.push_back(n); return true; };
        o.commit = [this](std::string& e) {
            if (fail_commit) { e = "injected"; return false; }
            ++commits;
            for (auto& j : journal) files[j.first] = j.second;
            for (auto& r : removed) files.erase(r);
            journal.clear(); removed.clear();
            return true;
        };
        o.write_backup = [this](const std::string& p, const std::vector<uint8_t>& d, std::string& e) {
            if (fail_backup) { e = "sd card full"; return false; }
            sd[p] = d;
            return true;
        };
        o.free_space = [this](int64_t& b) { if (!free_known) return false; b = free_bytes; return true; };
        return o;
    }
};

static void test_upload_pieces() {
    // base64 (RFC 4648 vectors)
    auto b64 = [](const char* t) { return base64_encode((const uint8_t*)t, std::strlen(t)); };
    CHECK(b64("") == "" && b64("f") == "Zg==" && b64("fo") == "Zm8=" && b64("foo") == "Zm9v");
    CHECK(b64("foob") == "Zm9vYg==" && b64("fooba") == "Zm9vYmE=" && b64("foobar") == "Zm9vYmFy");

    // config
    Config c; std::string err;
    CHECK(parse_config("{\"github_repo\":\"me/repo\", \"github_token\": \"tok\", \"extra\": 5, \"flag\": true}", c, err));
    CHECK(c.github_repo == "me/repo" && c.github_token == "tok" && c.branch == "inbox" && c.inbox_dir == "inbox");
    CHECK(parse_config("{\"github_repo\":\"a/b\",\"github_token\":\"t\",\"inbox_dir\":\"x/y/\",\"api_base\":\"http://h:1/\"}", c, err));
    CHECK(c.inbox_dir == "x/y" && c.api_base == "http://h:1");
    // every key is optional now: a config with only some keys parses, upload_ready() says what is missing
    CHECK(parse_config("{\"github_repo\":\"norepo\",\"github_token\":\"t\"}", c, err) && !c.upload_ready() && c.upload_missing().find("owner/name") != std::string::npos);
    CHECK(parse_config("{\"github_repo\":\"a/b\"}", c, err) && !c.upload_ready() && c.upload_missing() == "github_token");
    CHECK(parse_config("{}", c, err) && !c.upload_ready() && c.upload_missing() == "github_repo, github_token" && c.save_mode == SaveMode::Safe);
    // uploads never go to the code branches
    CHECK(parse_config("{\"github_repo\":\"a/b\",\"github_token\":\"t\",\"branch\":\"main\"}", c, err) && !c.upload_ready() && c.upload_missing().find("branch") != std::string::npos);
    CHECK(parse_config("{\"github_repo\":\"a/b\",\"github_token\":\"t\",\"branch\":\"master\"}", c, err) && !c.upload_ready());
    CHECK(parse_config("{\"github_repo\":\"a/b\",\"github_token\":\"t\",\"branch\":\"uploads\"}", c, err) && c.upload_ready());
    CHECK(parse_config("{\"save_mode\": \"override\"}", c, err) && c.save_mode == SaveMode::Override && c.save_mode_set && !c.upload_ready() && c.warnings.empty());
    CHECK(parse_config("{}", c, err) && !c.save_mode_set);
    CHECK(parse_config("{\"save_mode\":\"APPEND\",\"github_repo\":\"a/b\",\"github_token\":\"t\"}", c, err) && c.save_mode == SaveMode::Append && c.upload_ready());
    CHECK(parse_config("{\"save_mode\":\"overide\"}", c, err) && c.save_mode == SaveMode::Safe && c.warnings.size() == 1);   // typo never selects a write mode
    CHECK(parse_config("{\"save_mode\": 3}", c, err) && c.save_mode == SaveMode::Safe && c.warnings.size() == 1);
    CHECK(std::string(save_mode_name(SaveMode::Safe)) == "safe" && std::string(save_mode_name(SaveMode::Override)) == "override" && std::string(save_mode_name(SaveMode::Append)) == "append");
    // save_mode plays no part in upload readiness
    CHECK(parse_config("{\"save_mode\":\"append\",\"github_repo\":\"a/b\",\"github_token\":\"t\"}", c, err) && c.upload_ready());
    CHECK(parse_config("{\"save_mode\":\"nonsense\",\"github_repo\":\"a/b\",\"github_token\":\"t\"}", c, err) && c.upload_ready());
    CHECK(!parse_config("not json", c, err));
    CHECK(!parse_config("{\"github_repo\":\"a/b\",\"github_token\":", c, err));

    // set_save_mode_in_json: only save_mode changes, everything else (token!) stays byte-for-byte
    {
        std::string out, e2;
        CHECK(set_save_mode_in_json("", SaveMode::Override, out, e2) && out == "{\n  \"save_mode\": \"override\"\n}\n");
        CHECK(set_save_mode_in_json("  \n ", SaveMode::Append, out, e2) && out == "{\n  \"save_mode\": \"append\"\n}\n");
        CHECK(set_save_mode_in_json("{}", SaveMode::Override, out, e2) && out == "{\n  \"save_mode\": \"override\"\n}");
        const std::string full = "{\n  \"github_repo\": \"a/b\",\n  \"github_token\": \"github_pat_SECRET\",\n  \"save_mode\": \"safe\",\n  \"branch\": \"main\"\n}\n";
        CHECK(set_save_mode_in_json(full, SaveMode::Append, out, e2));
        std::string expect = full; expect.replace(expect.find("\"safe\""), 6, "\"append\"");
        CHECK(out == expect);                                                    // one value replaced, nothing else touched
        CHECK(set_save_mode_in_json(out, SaveMode::Append, out, e2) && out == expect);   // idempotent
        const std::string nokey = "{\"github_repo\":\"a/b\",\"github_token\":\"github_pat_SECRET\"}";
        CHECK(set_save_mode_in_json(nokey, SaveMode::Override, out, e2));
        CHECK(out.find("\"github_token\":\"github_pat_SECRET\"") != std::string::npos && out.find("\"github_repo\":\"a/b\"") != std::string::npos);
        CHECK(parse_config(out, c, err) && c.save_mode == SaveMode::Override && c.upload_ready() && c.github_token == "github_pat_SECRET");
        CHECK(set_save_mode_in_json("{\"save_mode\": 3, \"x\": \"y\"}", SaveMode::Safe, out, e2) && out == "{\"save_mode\": \"safe\", \"x\": \"y\"}");
        CHECK(set_save_mode_in_json("{\"save_mode\":\"overide\"}", SaveMode::Safe, out, e2) && out == "{\"save_mode\":\"safe\"}");   // typo repaired
        CHECK(set_save_mode_in_json("{\"save_mode\":\"a\",\"save_mode\":\"b\"}", SaveMode::Append, out, e2) && out == "{\"save_mode\":\"append\",\"save_mode\":\"append\"}");
        CHECK(!set_save_mode_in_json("not json", SaveMode::Safe, out, e2) && e2.find("not valid JSON") != std::string::npos);
        CHECK(!set_save_mode_in_json("{\"github_token\": \"abc", SaveMode::Safe, out, e2));   // truncated file is never overwritten
    }

    // GitHub upload request + status mapping (fake HTTP)
    Config cfg; cfg.github_repo = "me/repo"; cfg.github_token = "SECRET"; cfg.author_name = "yurigm1"; cfg.author_email = "1+yurigm1@users.noreply.github.com";
    HttpRequest seen; long status = 201; std::string body;
    HttpFn fake = [&](const HttpRequest& r) { seen = r; HttpResponse x; x.status = status; x.body = body; return x; };
    std::string res;
    std::vector<uint8_t> payload = {'h', 'i'};
    CHECK(github_put_file(cfg, "diag-1.zip", payload, "diagnostics \"x\"", fake, res) && res == "inbox/diag-1.zip");
    CHECK(seen.method == "PUT" && seen.url == "https://api.github.com/repos/me/repo/contents/inbox/diag-1.zip");
    CHECK(seen.body.find("\"content\":\"aGk=\"") != std::string::npos);
    CHECK(seen.body.find("\"branch\":\"inbox\"") != std::string::npos && seen.body.find("\"committer\":{\"name\":\"yurigm1\"") != std::string::npos);
    CHECK(seen.body.find("diagnostics \\\"x\\\"") != std::string::npos);  // message is JSON-escaped
    bool auth = false; for (auto& h : seen.headers) if (h.first == "Authorization" && h.second == "Bearer SECRET") auth = true;
    CHECK(auth);
    status = 401; CHECK(!github_put_file(cfg, "a.zip", payload, "m", fake, res) && res.find("401") != std::string::npos);
    status = 403; body = "{\"message\":\"Resource not accessible by personal access token\"}";
    CHECK(!github_put_file(cfg, "a.zip", payload, "m", fake, res) && res.find("Contents") != std::string::npos && res.find("Resource not accessible") != std::string::npos);
    status = 404; CHECK(!github_put_file(cfg, "a.zip", payload, "m", fake, res) && res.find("404") != std::string::npos);
    status = 422; body = "{\"message\":\"sha wasn't supplied\"}"; CHECK(!github_put_file(cfg, "a.zip", payload, "m", fake, res) && res.find("sha") != std::string::npos);
    // credentials check (GET, read only)
    status = 200; body = "{}";
    CHECK(github_check_repo(cfg, fake, res) && res.find("Credentials OK") != std::string::npos && res.find("Write access") != std::string::npos);
    CHECK(seen.method == "GET" && seen.url == "https://api.github.com/repos/me/repo/branches/inbox" && seen.body.empty());
    status = 401; CHECK(!github_check_repo(cfg, fake, res) && res.find("401") != std::string::npos);
    status = 404; CHECK(!github_check_repo(cfg, fake, res) && res.find("404") != std::string::npos);
    { Config none; CHECK(!github_check_repo(none, fake, res) && res.find("github_repo") != std::string::npos); }
    HttpFn down = [](const HttpRequest&) { HttpResponse x; x.error = "could not resolve host"; return x; };
    CHECK(!github_put_file(cfg, "a.zip", payload, "m", down, res) && res.find("resolve host") != std::string::npos);
    CHECK(!github_put_file(cfg, "../evil.zip", payload, "m", fake, res));  // unsafe names are refused
    CHECK(diag_zip_name("0.2.0-dev.abc+1", 2026, 11, 26, 9, 5, 7) == "diag-20261126-090507-0.2.0-dev.abc-1.zip");

    // diagnostics collection: newest first, only .log/.bin, caps respected, bundle is a valid zip
    std::map<std::string, std::vector<std::string>> dirs = {
        {"atmosphere/crash_reports", {"0100_a.log", "0200_b.log", "dumps", "0300_c.txt"}},
        {"atmosphere/fatal_errors", {"report_1.bin"}},
        {project::app_dir() + "/logs", {project::prefixed(".log"), project::prefixed(".log.old")}}};
    SdAccess sd;
    sd.list = [&](const std::string& d, std::vector<std::string>& n) { auto it = dirs.find(d); if (it == dirs.end()) return false; n = it->second; return true; };
    sd.read = [&](const std::string& p, std::vector<uint8_t>& d) { d.assign(p.begin(), p.end()); return p.find("dumps") == std::string::npos; };
    std::string summary;
    auto files = collect_diagnostics(sd, summary);
    CHECK(files.size() == 5);
    CHECK(files[0].zip_name == "crash_reports/0200_b.log" && files[1].zip_name == "crash_reports/0100_a.log");
    CHECK(summary.find("2 crash reports") != std::string::npos && summary.find("1 fatal error") != std::string::npos);
    CHECK(collect_diagnostics(sd, summary, 2).size() == 2);
    uint16_t dd, dt; dos_datetime(2026, 11, 26, 9, 5, 7, dd, dt);
    auto zipbytes = build_diag_zip(files, dd, dt);
    { std::ofstream f("build-host/diag.zip", std::ios::binary); f.write((const char*)zipbytes.data(), zipbytes.size()); }
    CHECK(std::system("unzip -tq build-host/diag.zip >/dev/null") == 0);
}

static void test_album_and_flags() {
    Config c; std::string err;
    CHECK(parse_config("{}", c, err) && !c.diag_include_album);
    CHECK(parse_config("{\"diag_include_album\": true}", c, err) && c.diag_include_album);
    CHECK(parse_config("{\"diag_include_album\": 1, \"github_repo\":\"a/b\"}", c, err) && c.diag_include_album && c.github_repo == "a/b");
    CHECK(parse_config("{\"diag_include_album\": \"true\"}", c, err) && c.diag_include_album);
    CHECK(parse_config("{\"diag_include_album\": false}", c, err) && !c.diag_include_album);
    CHECK(parse_config("{\"diag_include_album\": 0}", c, err) && !c.diag_include_album);
    CHECK(parse_config("{\"diag_include_album\": \"maybe\"}", c, err) && !c.diag_include_album);

    CHECK(c.diag_include_album_count == 6 && !c.diag_include_cur_saves);
    CHECK(parse_config("{\"diag_include_album_count\": 12, \"diag_include_cur_saves\": true}", c, err) && c.diag_include_album_count == 12 && c.diag_include_cur_saves);
    CHECK(parse_config("{\"diag_include_album_count\": \"9\"}", c, err) && c.diag_include_album_count == 9);
    CHECK(parse_config("{\"diag_include_album_count\": 0}", c, err) && c.diag_include_album_count == 1);
    CHECK(parse_config("{\"diag_include_album_count\": 500}", c, err) && c.diag_include_album_count == kMaxAlbumCount);
    CHECK(parse_config("{\"diag_include_album_count\": \"lots\"}", c, err) && c.diag_include_album_count == 6);
    CHECK(parse_config("{\"diag_include_cur_saves\": 0}", c, err) && !c.diag_include_cur_saves);
    { // generic key writer: only that key changes, everything else is byte-for-byte
        std::string out;
        CHECK(set_key_in_json("{\n  \"github_token\": \"secret\",\n  \"diag_include_album\": false\n}\n", "diag_include_album", "true", out, err));
        CHECK(out == "{\n  \"github_token\": \"secret\",\n  \"diag_include_album\": true\n}\n");
        CHECK(set_key_in_json("{\"a\": \"b\"}", "diag_include_album_count", "9", out, err) && out.find("\"diag_include_album_count\": 9") != std::string::npos && out.find("\"a\": \"b\"") != std::string::npos);
        CHECK(set_key_in_json("", "diag_include_cur_saves", "true", out, err) && parse_config(out, c, err) && c.diag_include_cur_saves);
        CHECK(!set_key_in_json("{not json", "x", "1", out, err));
    }

    std::map<std::string, std::vector<std::string>> dirs = {
        {"Nintendo/Album", {"2025", "2026"}}, {"Nintendo/Album/2026", {"10", "11"}},
        {"Nintendo/Album/2026/11", {"01", "27"}}, {"Nintendo/Album/2026/11/27", {"20261127100000-a.jpg", "20261127110000-b.jpg", "x.mp4"}},
        {"Nintendo/Album/2026/11/01", {"20261101000000-c.jpg"}}};
    SdAccess sd;
    sd.list_dirs = [&](const std::string& d, std::vector<std::string>& n) { auto it = dirs.find(d); if (it == dirs.end()) return false; n = it->second; return true; };
    sd.list = sd.list_dirs;
    sd.read = [](const std::string& p, std::vector<uint8_t>& d) { d.assign(p.begin(), p.end()); return true; };
    std::string summary;
    auto a = collect_album(sd, summary, 2);
    CHECK(a.size() == 2 && a[0].zip_name == "album/20261127110000-b.jpg" && a[1].zip_name == "album/20261127100000-a.jpg");  // newest first, no videos
    CHECK(collect_album(sd, summary, 9).size() == 3);
    CHECK(collect_album(SdAccess{}, summary).empty());
    CHECK(collect_diagnostics(sd, summary).empty());  // the normal bundle never carries screenshots
}

static void test_reports() {
    CHECK(utc_epoch(1970, 1, 1, 0, 0, 0) == 0);
    CHECK(utc_epoch(2026, 11, 29, 13, 2, 41) == 1795957361);   // the crash report 01795957361_... of the first dev test
    std::map<std::string, std::vector<uint8_t>> files = {
        {"atmosphere/crash_reports/01795957361_0100b3600ae9a000.log", {1}}, {"atmosphere/crash_reports/01795721519_0100b3600ae9a000.log", {2}},
        {"atmosphere/crash_reports/readme.txt", {3}}, {"atmosphere/fatal_reports/01795955656_0100000000000023.log", {4}},
        {"atmosphere/fatal_errors/report_a.bin", {5}}, {"atmosphere/fatal_errors/report_b.bin", {6}}, {project::app_dir() + "/logs/" + project::prefixed(".log"), {7}},
        {"switch/other/keep.log", {8}}};
    auto dir_of = [](const std::string& p) { return p.substr(0, p.find_last_of('/')); };
    SdAccess sd;
    sd.list = [&](const std::string& d, std::vector<std::string>& n) {
        bool any = false;
        for (auto& f : files) if (dir_of(f.first) == d) { n.push_back(f.first.substr(d.size() + 1)); any = true; }
        return any;
    };
    sd.read = [&](const std::string& p, std::vector<uint8_t>& d) { auto it = files.find(p); if (it == files.end()) return false; d = it->second; return true; };
    sd.remove = [&](const std::string& p) { return files.erase(p) == 1; };
    std::string summary;
    CHECK(collect_diagnostics(sd, summary).size() == 6);                                  // all reports + the app log
    auto recent = collect_diagnostics(sd, summary, 60, 8u << 20, 1795957361 - 3600);      // only the last hour before the crash
    int crash = 0, fatal = 0;
    for (auto& f : recent) { crash += f.zip_name.compare(0, 13, "crash_reports") == 0; fatal += f.zip_name.compare(0, 13, "fatal_reports") == 0; }
    CHECK(crash == 1 && fatal == 1 && recent.size() == 5);                                // 1 crash, 1 fatal (28 min before), 2 fatal_errors, 1 log
    CHECK(clear_reports(sd, summary) && summary == "removed 5 report files");
    CHECK(files.count("atmosphere/crash_reports/readme.txt") == 1 && files.count(project::app_dir() + "/logs/" + project::prefixed(".log")) == 1 && files.count("switch/other/keep.log") == 1);
    CHECK(files.size() == 3);
    SdAccess ro = sd; ro.remove = nullptr;
    CHECK(!clear_reports(ro, summary));
    // a delete that fails is counted and reported (FFXSM test)
    files["atmosphere/crash_reports/01795957999_x.log"] = {9};
    SdAccess stuck = sd; stuck.remove = [](const std::string&) { return false; };
    CHECK(!clear_reports(stuck, summary) && summary.find("could not be deleted") != std::string::npos);
}

// Every file of the fixture (the JKSV export), as the platform would list it.
static FileList fixture_files(const std::string& dir) {
    FileList raw;
    for (const auto& n : testhooks::fixture_file_names()) raw.push_back({n, load(dir + "/" + n)});
    return raw;
}

// A counting retarget hook (template 1.7.0): append and the modded zip must call it with the NEW slot's name.
static int g_retarget_calls = 0;
static std::string g_retarget_last;
static ffsm::RetargetRegistrar g_retarget_reg([](const std::string& target, std::vector<uint8_t>&) {
    ++g_retarget_calls;
    g_retarget_last = target;
    return true;
});

static void test_apply(const std::string& dir) {
    const FileList raw = fixture_files(dir);
    auto entries = make_entries(raw);
    std::vector<const SaveEntry*> slots;
    const SaveEntry* other = nullptr;
    for (auto& e : entries) {
        if (e.info.is_slot && e.info.valid) slots.push_back(&e);
        else if (!e.info.is_slot && game::is_save_file_name(e.name) && !other) other = &e;
    }
    CHECK(slots.size() >= 2);
    if (slots.size() < 2) return;
    const SaveEntry& src = *slots[1];
    std::vector<uint8_t> work = src.data;
    CHECK(testhooks::make_edit(src.name, work) && work != src.data && game::inspect(src.name, work).valid);
    uint16_t dd, dt; dos_datetime(2026, 11, 26, 12, 0, 0, dd, dt);
    const std::string bk = "backups/Yu/test.zip";
    auto fresh = [&]() { FakeSave f; for (auto& r : raw) f.files[r.first] = r.second; return f; };
    std::vector<std::string> names;
    for (auto& r : raw) names.push_back(r.first);

    // override: happy path, the backup holds the original, every other file untouched, verify_final catches later damage
    { FakeSave f = fresh(); auto io = f.io();
      auto r = apply_edit(io, ApplyOp::Override, src, work, bk, dd, dt);
      CHECK(r.ok && r.committed && r.target == src.name && f.commits == 1 && r.backup_rel == bk && f.sd.count(bk) == 1);
      CHECK(game::inspect(src.name, f.files[src.name]).valid && f.files[src.name] != src.data);
      for (auto& e : entries) if (e.name != src.name) CHECK(f.files[e.name] == e.data);
      CHECK(verify_final(r.snapshot, ApplyOp::Override, r.target, r.edited, f.view()).empty());
      ZipFiles z; std::string err;
      CHECK(read_zip(f.sd[bk], z, err));
      bool found = false;
      for (auto& x : z) if (x.first == src.name) { found = true; CHECK(x.second == src.data); }
      CHECK(found && z.size() == raw.size());
      auto bad = f.view(); for (auto& x : bad) if (x.first == slots[0]->name) x.second[x.second.size() / 2] ^= 1;
      CHECK(!verify_final(r.snapshot, ApplyOp::Override, r.target, r.edited, bad).empty()); }

    // every failure before the commit leaves the permanent state untouched and never commits
    { FakeSave f = fresh(); f.fail_backup = true; auto io = f.io();
      auto r = apply_edit(io, ApplyOp::Override, src, work, bk, dd, dt);
      CHECK(!r.ok && f.commits == 0 && f.writes == 0 && f.journal.empty() && r.error.find("backup") != std::string::npos); }
    { FakeSave f = fresh(); f.fail_write = true; auto io = f.io();
      auto r = apply_edit(io, ApplyOp::Override, src, work, bk, dd, dt);
      CHECK(!r.ok && !r.committed && f.commits == 0 && f.sd.count(bk) == 1 && r.error.find("Nothing was changed") != std::string::npos); }
    { FakeSave f = fresh(); f.corrupt_after_write = true; auto io = f.io();
      auto r = apply_edit(io, ApplyOp::Override, src, work, bk, dd, dt);
      CHECK(!r.ok && f.commits == 0 && r.error.find("Verification failed") != std::string::npos); }
    { FakeSave f = fresh(); f.fail_commit = true; auto io = f.io();
      auto r = apply_edit(io, ApplyOp::Override, src, work, bk, dd, dt);
      CHECK(!r.ok && !r.committed && f.commits == 0 && f.files[src.name] == src.data && r.error.find("commit failed") != std::string::npos); }
    { FakeSave f = fresh(); f.files[src.name][src.data.size() / 2] ^= 1; auto io = f.io();   // changed since it was loaded
      auto r = apply_edit(io, ApplyOp::Override, src, work, bk, dd, dt);
      CHECK(!r.ok && f.writes == 0 && f.sd.empty() && r.error.find("changed since it was loaded") != std::string::npos); }
    { FakeSave f = fresh(); auto io = f.io();                                                    // no change at all
      auto r = apply_edit(io, ApplyOp::Override, src, src.data, bk, dd, dt);
      CHECK(!r.ok && f.writes == 0 && f.sd.empty() && r.error.find("nothing to change") != std::string::npos); }
    if (other) { FakeSave f = fresh(); auto io = f.io();                                         // a settings file is not a slot
      auto r = apply_edit(io, ApplyOp::Override, *other, other->data, bk, dd, dt);
      CHECK(!r.ok && f.writes == 0 && f.sd.empty()); }

    // append: the name the game picks, nothing else changes; refused when no slot is free; space check
    const std::string next = game::next_slot_filename(names, src.name);
    if (!next.empty()) {
        { FakeSave f = fresh(); auto io = f.io();
          auto r = apply_edit(io, ApplyOp::Append, src, work, bk, dd, dt);
          CHECK(r.ok && r.target == next && f.files.count(next) == 1 && f.files[src.name] == src.data && game::inspect(next, f.files[next]).valid);
          CHECK(verify_final(r.snapshot, ApplyOp::Append, r.target, r.edited, f.view()).empty());
          CHECK(r.target_label == slot_label(game::inspect(next, f.files[next]), next) && !r.target_label.empty()); }
        { FakeSave f = fresh(); f.free_bytes = 100; auto io = f.io();
          auto r = apply_edit(io, ApplyOp::Append, src, work, bk, dd, dt);
          CHECK(!r.ok && f.writes == 0 && r.error.find("free space") != std::string::npos); }
        { FakeSave f = fresh(); f.free_known = false; auto io = f.io();                          // unknown free space: allowed
          CHECK(apply_edit(io, ApplyOp::Append, src, work, bk, dd, dt).ok); }
        { FakeSave f = fresh(); std::vector<std::string> all = names;                            // every slot taken
          for (int i = 0; i < 10000; ++i) { const std::string n = game::next_slot_filename(all, src.name); if (n.empty()) break; all.push_back(n); f.files[n] = src.data; }
          CHECK(game::next_slot_filename(all, src.name).empty());
          auto io = f.io();
          auto r = apply_edit(io, ApplyOp::Append, src, work, bk, dd, dt);
          CHECK(!r.ok && f.writes == 0 && f.sd.empty() && r.error.find(game::no_free_slot_text()) != std::string::npos); }
    }

    // the source name reaches the game: append and the modded zip use next_slot_filename(names, <source slot>) for EVERY source
    // slot (a game with several series picks the series from it), finalize / doc_open see the same name
    for (const SaveEntry* sp : slots) {
        std::vector<uint8_t> w = sp->data;
        if (!testhooks::make_edit(sp->name, w)) continue;
        const std::string want = game::next_slot_filename(names, sp->name);
        if (want.empty()) continue;
        CHECK(game::is_slot_name(want) && std::find(names.begin(), names.end(), want) == names.end());
        FakeSave f = fresh(); auto io = f.io();
        const int calls0 = g_retarget_calls;
        auto r = apply_edit(io, ApplyOp::Append, *sp, w, bk, dd, dt);
        CHECK(r.ok && r.target == want && game::inspect(want, f.files[want]).valid);
        CHECK(g_retarget_calls == calls0 + 1 && g_retarget_last == want);   // the retarget hook saw the target name
        auto mr = build_modded_zip(entries, *sp, w, dd, dt);
        CHECK(mr.ok && mr.slot == want);
        CHECK(g_retarget_calls == calls0 + 2 && g_retarget_last == want);
        game::Doc dd1; std::string e1;
        CHECK(game::doc_open(sp->name, sp->data, dd1, e1));
    }

    // delete
    { FakeSave f = fresh(); auto io = f.io();
      auto r = apply_edit(io, ApplyOp::Delete, src, {}, bk, dd, dt);
      CHECK(r.ok && r.target == src.name && f.files.count(src.name) == 0 && f.files.size() == raw.size() - 1 && f.sd.count(bk) == 1);
      CHECK(r.target_label == slot_label(src.info, src.name));   // the user sees the label, not the file name
      CHECK(verify_final(r.snapshot, ApplyOp::Delete, r.target, {}, f.view()).empty());
      CHECK(!verify_final(r.snapshot, ApplyOp::Delete, r.target, {}, FileList(raw.begin(), raw.end())).empty()); }
    if (other) { FakeSave f = fresh(); auto io = f.io();
      auto r = apply_edit(io, ApplyOp::Delete, *other, {}, bk, dd, dt);
      CHECK(!r.ok && f.files.size() == raw.size() && f.sd.empty()); }

    // restore: one file, the whole backup, refusals and every injected failure
    {
        const FileList backup = raw;
        FileList valid_backup;
        for (auto& b : backup) if (game::is_save_file_name(b.first)) valid_backup.push_back(b);
        { FakeSave f = fresh(); f.files[src.name] = work; f.files[slots[0]->name][slots[0]->data.size() / 2] ^= 1; auto io = f.io();
          const auto damaged = f.files[slots[0]->name];
          FileList one = {{src.name, src.data}};
          auto r = apply_restore(io, one, bk, dd, dt);
          CHECK(r.ok && r.committed && r.restored.size() == 1 && r.restored[0] == src.name && f.commits == 1);
          CHECK(f.files[src.name] == src.data && f.files[slots[0]->name] == damaged);   // only the chosen file
          CHECK(verify_final_restore(r.snapshot, one, f.view()).empty()); }
        { FakeSave f = fresh(); f.files[src.name] = work; auto io = f.io();                       // whole backup
          auto r = apply_restore(io, valid_backup, bk, dd, dt);
          CHECK(r.ok && r.restored.size() == 1 && f.files[src.name] == src.data);
          ZipFiles z; std::string err;
          CHECK(read_zip(f.sd[bk], z, err));
          for (auto& x : z) if (x.first == src.name) CHECK(x.second == work); }                  // the pre-restore backup
        { FakeSave f = fresh(); auto io = f.io();                                                  // identical: nothing to do
          auto r = apply_restore(io, valid_backup, bk, dd, dt);
          CHECK(!r.ok && f.writes == 0 && f.sd.empty() && r.error.find("nothing to restore") != std::string::npos); }
        { FakeSave f = fresh(); f.files.erase(src.name); auto io = f.io();                         // a missing file comes back
          FileList one = {{src.name, src.data}};
          CHECK(apply_restore(io, one, bk, dd, dt).ok && f.files.count(src.name) == 1); }
        std::vector<uint8_t> broken = src.data; broken[broken.size() / 2] ^= 1;                    // invalid slot in a backup
        FileList evil = {{"../evil", {1}}}, odd = {{src.name, {1, 2, 3}}}, nonsave = {{"notes.txt", {1}}},
                 jksv = {{".nx_save_meta.bin", {1}}}, bad = {{src.name, broken}};
        { FakeSave f = fresh(); auto io = f.io();
          CHECK(!apply_restore(io, evil, bk, dd, dt).ok && !apply_restore(io, odd, bk, dd, dt).ok && !apply_restore(io, nonsave, bk, dd, dt).ok &&
                !apply_restore(io, jksv, bk, dd, dt).ok && !apply_restore(io, {}, bk, dd, dt).ok);
          CHECK(f.writes == 0 && f.sd.empty());
          CHECK(apply_restore(io, bad, bk, dd, dt).ok == game::restorable(src.name, broken)); }      // the game's rule decides
        const FileList one = {{src.name, src.data}};
        { FakeSave f = fresh(); f.files[src.name] = work; f.fail_backup = true; auto io = f.io();
          auto r = apply_restore(io, one, bk, dd, dt); CHECK(!r.ok && f.writes == 0 && f.commits == 0 && f.files[src.name] == work); }
        { FakeSave f = fresh(); f.files[src.name] = work; f.fail_write = true; auto io = f.io();
          auto r = apply_restore(io, one, bk, dd, dt); CHECK(!r.ok && f.commits == 0 && f.files[src.name] == work && f.sd.count(bk) == 1); }
        { FakeSave f = fresh(); f.files[src.name] = work; f.corrupt_after_write = true; auto io = f.io();
          auto r = apply_restore(io, one, bk, dd, dt); CHECK(!r.ok && f.commits == 0 && r.error.find("Verification failed") != std::string::npos && f.files[src.name] == work); }
        { FakeSave f = fresh(); f.files[src.name] = work; f.fail_commit = true; auto io = f.io();
          auto r = apply_restore(io, one, bk, dd, dt); CHECK(!r.ok && !r.committed && f.files[src.name] == work); }
    }
    CHECK(std::string(apply_op_name(ApplyOp::Override)) == "override" && std::string(apply_op_name(ApplyOp::Append)) == "append" && std::string(apply_op_name(ApplyOp::Delete)) == "delete");
}

// Sorting, the modded zip (safe mode), change descriptions through the game's describers.
static void test_entries_and_modded(const std::string& dir) {
    const FileList raw = fixture_files(dir);
    auto entries = make_entries(raw);
    bool seen_other = false;
    int last_group = -1, last_slot = -1;
    for (auto& e : entries) {   // slots first (by group, then slot number), then the other files
        if (!e.info.is_slot) { seen_other = true; continue; }
        CHECK(!seen_other);
        CHECK(e.info.group > last_group || (e.info.group == last_group && e.info.slot > last_slot));
        if (e.info.group != last_group) last_slot = -1;
        last_group = e.info.group; last_slot = e.info.slot;
    }
    const SaveEntry* src = nullptr;
    for (auto& e : entries) if (e.info.is_slot && e.info.valid) { src = &e; break; }
    CHECK(src != nullptr);
    if (!src) return;
    std::vector<uint8_t> work = src->data;
    CHECK(testhooks::make_edit(src->name, work));
    uint16_t dd, dt; dos_datetime(2026, 11, 26, 12, 0, 0, dd, dt);
    auto mr = build_modded_zip(entries, *src, work, dd, dt);
    std::vector<std::string> names;
    for (auto& r : raw) names.push_back(r.first);
    const std::string want_slot = game::next_slot_filename(names, src->name);
    if (want_slot.empty()) {
        // a game that cannot create a new slot yet (file names unknown): the modded zip is refused with the game's text
        CHECK(!mr.ok && mr.error.find(game::no_free_slot_text()) != std::string::npos);
    } else {
        CHECK(mr.ok && mr.slot == want_slot);
    }
    ZipFiles z; std::string err;
    if (mr.ok) CHECK(read_zip(mr.zip, z, err) && z.size() == raw.size() + 1);
    for (auto& x : z) {
        if (x.first == mr.slot) { CHECK(game::inspect(x.first, x.second).valid); continue; }
        bool same = false;
        for (auto& r : raw) same = same || (r.first == x.first && r.second == x.second);
        CHECK(same);   // the original files go in unchanged
    }
    for (auto& e : entries) if (!e.info.is_slot) { CHECK(!build_modded_zip(entries, e, e.data, dd, dt).ok); break; }
    // labels (template 1.9.0): the zip result and the new-slot preview name slots by SaveInfo::label
    {
        const NewSlotPreview pv = preview_new_slot(entries, *src, work);
        CHECK(pv.name == want_slot);
        if (!want_slot.empty()) {
            std::vector<uint8_t> ed = work;
            CHECK(game::finalize(src->name, ed) && retarget_for_slot(want_slot, ed));
            CHECK(pv.label == slot_label(game::inspect(want_slot, ed), want_slot) && !pv.label.empty());
            CHECK(mr.slot_label == pv.label && !mr.replaced);
        } else {
            CHECK(pv.label.empty() && pv.error.find(game::no_free_slot_text()) != std::string::npos);
        }
        // Replace: same file set, only the edited slot differs (= finalize(work)), valid under its own name
        auto rr = build_modded_zip(entries, *src, work, dd, dt, ModdedChoice::Replace);
        CHECK(rr.ok && rr.replaced && rr.slot == src->name && rr.slot_label == slot_label(src->info, src->name));
        ZipFiles rz; std::string rerr;
        CHECK(read_zip(rr.zip, rz, rerr) && rz.size() == raw.size());
        std::vector<uint8_t> fin = work;
        CHECK(game::finalize(src->name, fin));
        for (auto& x : rz) {
            if (x.first == src->name) { CHECK(x.second == fin && game::inspect(x.first, x.second).valid); continue; }
            bool same = false;
            for (auto& r : raw) same = same || (r.first == x.first && r.second == x.second);
            CHECK(same);
        }
        // a non-slot file is refused for both choices
        for (auto& e : entries) if (!e.info.is_slot) { CHECK(!build_modded_zip(entries, e, e.data, dd, dt, ModdedChoice::Replace).ok); break; }
    }
    CHECK(modded_zip_name(2026, 11, 26, 9, 5, 7) == project::prefixed("_modded_20261126-090507.zip"));

    // the game's describers see the edit; nothing for an unchanged file; doc round trip
    CHECK(describe_file_changes(src->name, src->data, src->data).empty());
    CHECK(!describe_file_changes(src->name, src->data, work).empty());
    game::Doc d; std::string e2;
    CHECK(game::doc_open(src->name, src->data, d, e2) && game::doc_file(d) == src->data && game::doc_same(d, d));
    std::vector<uint8_t> copy = src->data;
    CHECK(game::finalize(src->name, copy) && copy == src->data);   // finalize on a valid file changes nothing
    for (auto& e : entries)
        if (!e.info.is_slot) { game::Doc x; std::string why; CHECK(!game::doc_open(e.name, e.data, x, why) || !e.info.is_slot); }
}

static void test_summary_and_history() {
    // pending summary and collapsing of long lists
    std::vector<Change> ch = {{"Gil", "1", "2", "Gil"}, {"A level", "1", "2", "character|characters"}, {"B level", "1", "2", "character|characters"},
                              {"Item 1", "x", "y", "item|items"}, {"Flag", "off", "on", ""}};
    CHECK(pending_summary(ch) == "Gil, 2 characters, 1 item, 1 other change" && pending_summary({}) == "none");
    std::vector<Change> many;
    for (int i = 0; i < 20; ++i) many.push_back({"Item slot " + std::to_string(i), "Empty", "x99", "item|items"});
    many.push_back({"Gil", "1", "2", "Gil"});
    collapse_changes(many, 8);
    CHECK(many.size() == 2 && many[0].count == 20 && many[0].label == "Items changed (x20)" && pending_summary(many) == "20 items, Gil");
    CHECK(group_digits(0) == "0" && group_digits(1000) == "1.000" && group_digits(9999999, ',') == "9,999,999");
    { unsigned long long v = 0;
      CHECK(parse_amount("9.999.999", v) && v == 9999999 && parse_amount(" 12 345 ", v) && v == 12345);
      CHECK(!parse_amount("", v) && !parse_amount("12a", v) && !parse_amount("-5", v) && !parse_amount("99999999999999999999999", v)); }
    // history: round trip, tolerant parsing (records of any app id still read), safe names
    HistoryRecord r;
    r.date_utc = "2026-11-26 19:00:00 UTC"; r.app = "0.1.0"; r.user = "Yu"; r.action = "edit"; r.mode = "safe";
    r.source = "slot01 (3:04:05)"; r.target = "modded/x.zip"; r.result = "OK"; r.changes = {"Gil: 1 > 2"}; r.files = {"slot04"};
    const std::string txt = format_history(r);
    CHECK(txt.compare(0, std::string(project::kAppId).size() + 9, project::prefixed(" history ")) == 0);
    HistoryRecord q;
    CHECK(parse_history(txt, q) && q.user == "Yu" && q.changes.size() == 1 && q.files.size() == 1 && q.backup == "-");
    CHECK(parse_history("ffxsm history 1\nuser: A\nchanges:\n", q) && parse_history("ffrsm history 1\r\nuser: B\r\nchanges:\r\nGil: 1 > 2\r\n", q) && q.changes.size() == 1);
    CHECK(!parse_history("", q) && !parse_history("hello\nworld", q) && !parse_history(" history 1\n", q) && !parse_history("a/b history 1\n", q));
    CHECK(history_file_name(2026, 11, 26, 9, 5, 7, "edit", "slot01") == "20261126-090507_edit_slot01.txt");
    CHECK(safe_path_component("A/B:C*?") == "A_B_C__" && safe_path_component("") == "_" && safe_path_component(std::string(80, 'x')).size() == 40);
}

// History records carry the game (template 1.8.0); older records without it still parse and name the game via their backup path.
static void test_history_titles() {
    HistoryRecord r;
    r.date_utc = "2026-12-02 10:00:00 UTC"; r.user = "u"; r.action = "edit"; r.mode = "append"; r.source = "slot01 (x)";
    r.target = "slot02"; r.backup = "backups/0100AA001415E000/u/x_backup_20261202-100000_before-append.zip"; r.result = "OK";
    r.title_id = "0100AA001415E000"; r.title = "FINAL FANTASY VI";
    HistoryRecord back;
    CHECK(parse_history(format_history(r), back) && back.title_id == r.title_id && back.title == r.title && back.backup == r.backup);
    CHECK(record_title_id(back) == "0100AA001415E000");
    // a record written by an older build: no title lines
    HistoryRecord old = r; old.title_id.clear(); old.title.clear();
    const std::string text = format_history(old);
    CHECK(text.find("title_id") == std::string::npos && text.find("title:") == std::string::npos);
    HistoryRecord o2;
    CHECK(parse_history(text, o2) && o2.title_id.empty() && o2.title.empty());
    CHECK(record_title_id(o2) == "0100AA001415E000");                 // from the backup path
    o2.backup = "-";
    CHECK(record_title_id(o2).empty());
    o2.backup = "backups/PC test user/x.zip";                          // the legacy folder names no game
    CHECK(record_title_id(o2).empty());
    CHECK(title_id_from_backup_rel("backups/0100000000DE1000/u/a.zip") == "0100000000DE1000");
    CHECK(title_id_from_backup_rel("backups/0100000000DE1000").empty() == false);
    CHECK(title_id_from_backup_rel("backups/0100000000DE10009/u/a.zip").empty());
    CHECK(title_id_from_backup_rel("modded/x.zip").empty());

    // find_backups: every title folder of the user, newest first, with the title index
    std::map<std::string, std::vector<std::string>> dirs;
    const std::string app = project::app_dir();
    const std::string t0 = project::titles()[0].id, t1 = project::titles().back().id;
    dirs[app + "/backups/" + t0 + "/PC test user"] = {"x_backup_20261201-100000_manual.zip", "readme.txt"};
    dirs[app + "/backups/" + t1 + "/PC test user"] = {"x_backup_20261202-090000_before-append.zip"};
    dirs[app + "/backups/" + t1 + "/Other user"] = {"x_backup_20261203-090000_manual.zip"};
    dirs[app + "/backups/0100999999999999/PC test user"] = {"x_backup_20261130-090000_manual.zip"};   // a title the project does not list
    dirs[app + "/backups/PC test user"] = {"x_backup_20261129-090000_manual.zip"};                      // legacy folder
    SdAccess sd;
    sd.list = [&](const std::string& d, std::vector<std::string>& n) { auto i = dirs.find(d); if (i == dirs.end()) return false; n = i->second; return true; };
    sd.list_dirs = [&](const std::string& d, std::vector<std::string>& n) {
        if (d != app + "/backups") return false;
        for (auto& e : dirs) { const std::string pre = app + "/backups/"; if (e.first.compare(0, pre.size(), pre) == 0) { std::string f = e.first.substr(pre.size()); f = f.substr(0, f.find('/')); if (std::find(n.begin(), n.end(), f) == n.end()) n.push_back(f); } }
        return true;
    };
    sd.read = [&](const std::string&, std::vector<uint8_t>& d) { d.assign(3, 0); return true; };
    auto found = find_backups(sd, app, "PC test user");
    if (project::multi_title()) {
        CHECK(found.size() == 3);   // t0 manual, t1 before-append, the unlisted title; the legacy folder and the other user are not listed
        if (found.size() == 3) {
            CHECK(found[0].name.find("20261202") != std::string::npos && found[0].title_id == t1 && found[0].title_index == static_cast<int>(project::titles().size()) - 1);
            CHECK(found[1].name.find("20261201") != std::string::npos && found[1].title_id == t0 && found[1].title_index == 0);
            CHECK(found[2].title_id == "0100999999999999" && found[2].title_index == -1 && found[2].rel == "backups/0100999999999999/PC test user/" + found[2].name);
            CHECK(found[0].size == 3 && found[0].rel == "backups/" + t1 + "/PC test user/" + found[0].name);
        }
    } else {
        CHECK(found.size() == 2 && found[0].title_index == 0);   // TITLE_ID folder and the legacy folder
    }
}

static void test_history_labels() {
    HistoryRecord r;
    r.date_utc = "2026-12-02 10:00:00 UTC"; r.user = "u"; r.action = "append"; r.mode = "safe"; r.source = "ookrb+x (Rukus, Gil 500)";
    r.source_label = "Slot 1"; r.target = "modded/x.zip (new slot Slot 3)"; r.result = "OK"; r.files = {"Lnbq+y"}; r.file_labels = {"Slot 3"};
    HistoryRecord b;
    CHECK(parse_history(format_history(r), b));
    CHECK(b.source_label == "Slot 1" && b.file_labels.size() == 1 && b.file_labels[0] == "Slot 3" && b.files[0] == "Lnbq+y");
    CHECK(record_source_label(b) == "Slot 1" && record_source_text(b) == "Slot 1 (Rukus, Gil 500)" && record_file_label(b, 0) == "Slot 3");
    // a record of an earlier build has no labels: the file names show, nothing breaks
    HistoryRecord o;
    CHECK(parse_history(project::prefixed(" history 1\nsource: slot01 (3:04:05)\nfiles: slot01\nchanges:\nGil: 1 > 2\n"), o));
    CHECK(o.source_label.empty() && o.file_labels.empty());
    CHECK(record_source_label(o) == "slot01" && record_source_text(o) == "slot01 (3:04:05)" && record_file_label(o, 0) == "slot01");
    CHECK(record_file_label(o, 5).empty());
    // labels never carry the list separator
    r.file_labels = {"a,b", "c"}; r.files = {"f1", "f2"};
    HistoryRecord c;
    CHECK(parse_history(format_history(r), c) && c.file_labels.size() == 2 && c.file_labels[0] == "a b" && c.file_labels[1] == "c");
}

static void test_diag_titles() {
    // layout of a save file in the bundle: flat for one title, saves/<TITLE_ID>/<file> for several
    CHECK(diag_save_zip_name(false, "", "slot01") == "saves/slot01");
    CHECK(diag_save_zip_name(true, "0100000000DE0000", "slot01") == "saves/0100000000DE0000/slot01");
    // info.txt lines
    CHECK(diag_saves_info({}).empty());
    CHECK(diag_saves_info({{"FF I", 23, ""}, {"FF II", 1, ""}}) == "saves included: FF I (23 files), FF II (1 file)\n");
    CHECK(diag_saves_info({{"FF I", 23, ""}, {"FF III", 0, "no save data"}}) ==
          "saves included: FF I (23 files)\nsaves skipped: FF III (no save data)\n");
    CHECK(diag_saves_info({{"FF III", 0, "no save data"}}) == "saves skipped: FF III (no save data)\n");

    const auto& ts = project::titles();
    const int n = static_cast<int>(ts.size());
    auto parse = [](const std::string& json) { Config c; std::string err; CHECK(parse_config(json, c, err)); return c; };
    auto q = [](const std::string& v) { return "\"" + v + "\""; };
    std::vector<int> every;
    for (int i = 0; i < n; ++i) every.push_back(i);
    // absent, "all": every title, no warning
    { Config c = parse("{}"); CHECK(c.diag_save_titles_all && diag_save_title_indexes(c) == every && c.warnings.empty()); }
    { Config c = parse("{\"diag_save_titles\":\"all\"}"); CHECK(c.diag_save_titles_all && diag_save_title_indexes(c) == every && c.warnings.empty()); }
    { Config c = parse("{\"diag_save_titles\":\"ALL\"}"); CHECK(c.diag_save_titles_all && c.warnings.empty()); }
    // a list: short name, full name, title id, case-insensitive, in title order, duplicates once
    { Config c = parse("{\"diag_save_titles\":[" + q(ts[n - 1].short_name) + "," + q(ts[0].name) + "]}");
      CHECK(!c.diag_save_titles_all && c.warnings.empty());
      const std::vector<int> want = n > 1 ? std::vector<int>{0, n - 1} : std::vector<int>{0};
      CHECK(diag_save_title_indexes(c) == want); }
    { std::string id = ts[n - 1].id;
      for (char& ch : id) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      Config c = parse("{\"diag_save_titles\":[ " + q(id) + " , " + q(id) + " ]}");
      CHECK(c.warnings.empty() && diag_save_title_indexes(c) == std::vector<int>{n - 1}); }
    // [] = no saves
    { Config c = parse("{\"diag_save_titles\":[]}"); CHECK(!c.diag_save_titles_all && diag_save_title_indexes(c).empty() && c.warnings.empty()); }
    // unknown entry: warning, matches nothing, the known ones still count
    { Config c = parse("{\"diag_save_titles\":[" + q(ts[0].short_name) + ",\"No Such Game\"]}");
      CHECK(c.warnings.size() == 1 && c.warnings[0].find("No Such Game") != std::string::npos && diag_save_title_indexes(c) == std::vector<int>{0}); }
    // wrong types: warning and every title (the default)
    { Config c = parse("{\"diag_save_titles\":\"FF I\"}"); CHECK(c.warnings.size() == 1 && c.diag_save_titles_all && diag_save_title_indexes(c) == every); }
    { Config c = parse("{\"diag_save_titles\":5}"); CHECK(c.warnings.size() == 1 && c.diag_save_titles_all); }
    { Config c = parse("{\"diag_save_titles\":true}"); CHECK(c.warnings.size() == 1 && c.diag_save_titles_all); }
    { Config c = parse("{\"diag_save_titles\":{\"a\":1}}"); CHECK(c.warnings.size() == 1 && c.diag_save_titles_all); }
    { Config c = parse("{\"diag_save_titles\":[1,2]}"); CHECK(c.warnings.size() == 1 && c.diag_save_titles_all && diag_save_title_indexes(c) == every); }
    { Config c = parse("{\"diag_save_titles\":[\"a\" \"b\"]}"); CHECK(c.warnings.size() == 1 && c.diag_save_titles_all); }
    // the other keys are unaffected
    { Config c = parse("{\"diag_save_titles\":[],\"github_repo\":\"a/b\",\"diag_include_cur_saves\":true}"); CHECK(c.github_repo == "a/b" && c.diag_include_cur_saves); }
}

// Dev builds (template 1.13.0): only a version spelled exactly x.y.z is a stable build.
// ---- backups and history management (template 1.14.0): bulk plans, restricted deletion, keep-manual rule, texts ----
struct MemSd {
    std::map<std::string, std::vector<uint8_t>> f;
    bool fail_remove = false;
    SdAccess access() {
        SdAccess a;
        a.list = [this](const std::string& dir, std::vector<std::string>& names) {
            bool any = false;
            for (auto& kv : f)
                if (kv.first.size() > dir.size() + 1 && kv.first.compare(0, dir.size() + 1, dir + "/") == 0 && kv.first.find('/', dir.size() + 1) == std::string::npos) {
                    names.push_back(kv.first.substr(dir.size() + 1));
                    any = true;
                }
            return any;
        };
        a.read = [this](const std::string& p, std::vector<uint8_t>& d) {
            auto it = f.find(p);
            if (it == f.end()) return false;
            d = it->second;
            return true;
        };
        a.remove = [this](const std::string& p) { return !fail_remove && f.erase(p) == 1; };
        return a;
    }
};
static BackupRef mk_backup(const std::string& title, const std::string& name, size_t size) {
    BackupRef b;
    b.title_id = title;
    b.name = project::prefixed("_backup_") + name;
    b.rel = "backups/" + title + "/Yu/" + b.name;
    b.size = size;
    return b;
}
static HistoryFileRef mk_hist(const std::string& stamp, const std::string& action, const std::string& title, const std::string& source,
                              const std::string& result = "OK") {
    HistoryFileRef h;
    h.name = stamp + "_" + action + "_slot01.txt";
    h.parsed = true;
    h.rec.action = action;
    h.rec.title_id = title;
    h.rec.source = source;
    h.rec.result = result;
    return h;
}

static void test_manage() {
    CHECK(backup_kind(project::prefixed("_backup_20261127-111856_manual.zip")) == BackupKind::Manual);
    CHECK(backup_kind(project::prefixed("_backup_20261127-111856_before-override.zip")) == BackupKind::Automatic);
    CHECK(backup_kind("odd.zip") == BackupKind::Automatic && std::string(backup_kind_name(BackupKind::Manual)) == "manual");

    const std::string A = "0100000000AAAA00", B = "0100000000BBBB00", C = "0100000000CCCC00", D = "0100000000DDDD00";
    std::vector<BackupRef> all = {
        mk_backup(A, "20261201-100000_manual.zip", 1024), mk_backup(A, "20261202-100000_manual.zip", 2048), mk_backup(A, "20261203-100000_manual.zip", 4096),
        mk_backup(A, "20261201-110000_before-override.zip", 1024), mk_backup(A, "20261202-110000_before-append.zip", 1024), mk_backup(A, "20261203-110000_before-restore.zip", 1024),
        mk_backup(B, "20261201-100000_manual.zip", 3072), mk_backup(B, "20261205-100000_manual.zip", 5120), mk_backup(B, "20261204-100000_manual.zip", 1024),
        mk_backup(B, "20261201-120000_before-override.zip", 2048), mk_backup(B, "20261202-120000_before-delete.zip", 2048),
        mk_backup(C, "20261201-100000_manual.zip", 1024), mk_backup(C, "20261201-130000_before-override.zip", 1024),
        mk_backup(D, "20261201-140000_before-override.zip", 1024), mk_backup(D, "20261202-140000_before-restore.zip", 1024)};
    auto names_of = [](const BulkPlan& p) { std::set<std::string> s; for (auto& b : p.remove) s.insert(b.rel); return s; };
    { BulkPlan p = plan_backup_bulk(all, "", BulkAction::DeleteAutomatic);          // every automatic backup, no manual one
      CHECK(p.remove.size() == 8 && p.n_automatic == 8 && p.n_manual == 0 && p.bytes_automatic == 10240 && p.bytes_manual == 0);
      for (auto& b : p.remove) CHECK(backup_kind(b.name) == BackupKind::Automatic); }
    { BulkPlan p = plan_backup_bulk(all, A, BulkAction::DeleteManual);              // manual only, one game
      CHECK(p.remove.size() == 3 && p.n_manual == 3 && p.n_automatic == 0 && p.bytes_manual == 7168);
      for (auto& b : p.remove) CHECK(b.title_id == A && backup_kind(b.name) == BackupKind::Manual); }
    { BulkPlan p = plan_backup_bulk(all, "", BulkAction::KeepNewestManual);         // newest manual of A, B and C stay
      CHECK(p.remove.size() == all.size() - 3 && p.kept_manual == 3);
      const auto n = names_of(p);
      CHECK(!n.count(mk_backup(A, "20261203-100000_manual.zip", 0).rel) && !n.count(mk_backup(B, "20261205-100000_manual.zip", 0).rel) &&
            !n.count(mk_backup(C, "20261201-100000_manual.zip", 0).rel));
      CHECK(n.count(mk_backup(A, "20261202-100000_manual.zip", 0).rel) && n.count(mk_backup(D, "20261201-140000_before-override.zip", 0).rel)); }
    { BulkPlan p = plan_backup_bulk(all, A, BulkAction::KeepNewestManual);          // only game A is touched
      CHECK(p.remove.size() == 5 && p.kept_manual == 1);
      for (auto& b : p.remove) CHECK(b.title_id == A); }
    { BulkPlan p = plan_backup_bulk(all, D, BulkAction::KeepNewestManual);          // a game without a manual backup: all of it goes
      CHECK(p.remove.size() == 2 && p.kept_manual == 0); }
    { BulkPlan p = plan_backup_bulk(all, B, BulkAction::DeleteAll);
      CHECK(p.remove.size() == 5 && p.n_manual == 3 && p.n_automatic == 2 && p.bytes() == 3072 + 5120 + 1024 + 2048 + 2048); }
    CHECK(plan_backup_bulk(all, "0100000000EEEE00", BulkAction::DeleteAll).remove.empty() && plan_backup_bulk({}, "", BulkAction::DeleteAll).remove.empty());
    { BulkPlan p = plan_backup_bulk(all, A, BulkAction::KeepNewestManual);
      const std::string t = bulk_confirm_text(p, BulkAction::KeepNewestManual, "FF I", "Yu");
      CHECK(t.find("keep 1 most recent manual") != std::string::npos && t.find("FF I, backups of Yu") != std::string::npos &&
            t.find("- 3 automatic") != std::string::npos && t.find("- 2 manual") != std::string::npos && t.find("cannot be undone") != std::string::npos);
      CHECK(bulk_second_confirm_text("all games").find("EVERY backup") != std::string::npos);
      CHECK(bulk_nothing_text(BulkAction::DeleteManual, "FF II").find("nothing to delete for FF II") != std::string::npos); }

    // restricted deletion
    const std::string app = "switch/ffsm/test", pre = project::prefixed("_backup_");
    MemSd sd;
    for (auto& b : all) sd.f[app + "/" + b.rel] = std::vector<uint8_t>(b.size, 1);
    sd.f[app + "/history/20261201-100000_edit_slot01.txt"] = {1};
    sd.f[app + "/config.json"] = {1};
    sd.f["atmosphere/x.zip"] = {1};
    std::string err;
    CHECK(!delete_backup(sd.access(), app, "../atmosphere/x.zip", pre, err) && !delete_backup(sd.access(), app, "backups/../config.json", pre, err) &&
          !delete_backup(sd.access(), app, "history/20261201-100000_edit_slot01.txt", pre, err) &&
          !delete_backup(sd.access(), app, "backups/" + A + "/Yu/notes.zip", pre, err) &&
          !delete_backup(sd.access(), app, "backups/" + A + "/Yu/" + pre + "x.txt", pre, err) && !delete_backup(sd.access(), app, "/backups/x.zip", pre, err) &&
          !delete_backup(sd.access(), app, "backups/" + A + "\\Yu\\" + pre + "x.zip", pre, err));
    CHECK(sd.f.count(app + "/history/20261201-100000_edit_slot01.txt") && sd.f.count(app + "/config.json") && sd.f.count("atmosphere/x.zip"));
    CHECK(is_deletable_backup_rel(all[0].rel, pre) && !is_deletable_backup_rel(all[0].rel, "other_backup_"));
    { BulkPlan p = plan_backup_bulk(all, B, BulkAction::DeleteAll);
      DeleteSummary s = delete_backups(sd.access(), app, pre, p.remove);
      CHECK(s.deleted == 5 && s.failed == 0 && s.freed == p.bytes());
      for (auto& b : p.remove) CHECK(!sd.f.count(app + "/" + b.rel));
      CHECK(sd.f.count(app + "/" + all[0].rel) == 1);                                   // another game's backup stays
      CHECK(s.text().find("Deleted 5 files") != std::string::npos);
      DeleteSummary again = delete_backups(sd.access(), app, pre, p.remove);              // already gone: failures are counted, not fatal
      CHECK(again.deleted == 0 && again.failed == 5 && !again.errors.empty() && again.text().find("5 could not be deleted") != std::string::npos);
      sd.fail_remove = true;
      DeleteSummary no = delete_backups(sd.access(), app, pre, {all[0]});
      CHECK(no.failed == 1 && no.deleted == 0); sd.fail_remove = false; }
    CHECK(backup_exists(sd.access(), app, all[0].rel) && !backup_exists(sd.access(), app, all[6].rel) && !backup_exists(sd.access(), app, "backups/nothing/x.zip"));
    CHECK(std::string(undo_missing_backup_text()) == "The backup this record needs is gone: cannot undo.");
    CHECK(delete_backup_confirm_text("2026-12-01 10:00:00  manual", "FF I", BackupKind::Manual, 2048, 2).find("2 Mod history entries need this backup") != std::string::npos &&
          delete_backup_confirm_text("x", "", BackupKind::Automatic, 100, 0).find("Mod history") == std::string::npos &&
          delete_backup_confirm_text("x", "FF I", BackupKind::Automatic, 100, 1).find("1 Mod history entry needs") != std::string::npos);

    // history: Clear history / keep manual
    CHECK(is_history_file_name("20261127-111856_edit_slot01.txt") && !is_history_file_name("../20261127-111856_edit_slot01.txt") &&
          !is_history_file_name("20261127-111856_edit_slot01.zip") && !is_history_file_name("config.json") && !is_history_file_name("2026-11-27_edit.txt"));
    const std::string man = pre + "20261201-100000_manual.zip", aut = pre + "20261201-110000_before-override.zip";
    std::vector<HistoryFileRef> h = {
        mk_hist("20261205-100000", "restore", B, aut), mk_hist("20261204-100000", "edit", B, "slot01"),
        mk_hist("20261203-100000", "restore", A, man, "FAILED: read"),                  // failed: does not count as a restore
        mk_hist("20261202-100000", "restore", A, man),                                  // the newest manual restore of A: kept
        mk_hist("20261201-120000", "restore", A, man), mk_hist("20261201-110000", "edit", A, "slot02"),
        mk_hist("20261130-100000", "restore", A, aut)};
    HistoryFileRef bad; bad.name = "20261129-100000_edit_slot03.txt"; bad.parsed = false; h.push_back(bad);
    CHECK(is_manual_restore_record(h[3].rec) && !is_manual_restore_record(h[2].rec) && !is_manual_restore_record(h[0].rec) && !is_manual_restore_record(h[1].rec));
    { auto p = plan_history_clear(h, "", true, true);                                   // every game: A keeps one, B and the unreadable go
      CHECK(p.kept == 1 && p.remove.size() == h.size() - 1 && !p.nothing_left_at_all);
      CHECK(std::find(p.remove.begin(), p.remove.end(), h[3].name) == p.remove.end() && std::find(p.remove.begin(), p.remove.end(), bad.name) != p.remove.end());
      CHECK(p.games_left_empty.size() == 1 && p.games_left_empty[0] == B);
      CHECK(history_empty_warning_text(p, "all games", true, {"FF II"}).find("FF II") != std::string::npos); }
    { auto p = plan_history_clear(h, A, true, true);                                    // one game with a keeper: no warning, others untouched
      CHECK(p.kept == 1 && p.remove.size() == 4 && p.games_left_empty.empty() && !p.nothing_left_at_all);
      CHECK(history_empty_warning_text(p, "FF I", false, {}).empty()); }
    { auto p = plan_history_clear(h, B, true, true);                                    // a game without a manual restore: all of it, with the warning
      CHECK(p.kept == 0 && p.remove.size() == 2 && p.nothing_left_at_all && p.games_left_empty.size() == 1);
      CHECK(history_empty_warning_text(p, "FF II", false, {"FF II"}) == "No history will be left for FF II: continue?"); }
    { auto p = plan_history_clear(h, "", true, false);                                  // plain clear: everything
      CHECK(p.kept == 0 && p.remove.size() == h.size() && p.nothing_left_at_all);
      CHECK(history_empty_warning_text(p, "all games", true, {}) == "No history will be left for all games: continue?"); }
    { std::vector<HistoryFileRef> only = {mk_hist("20261201-100000", "edit", A, "slot01"), mk_hist("20261202-100000", "restore", A, aut)};
      auto p = plan_history_clear(only, "", true, true);
      CHECK(p.kept == 0 && p.remove.size() == 2 && p.nothing_left_at_all && p.games_left_empty.size() == 1); }
    { std::vector<HistoryFileRef> one = {mk_hist("20261201-100000", "edit", "", "slot01"), mk_hist("20261202-100000", "restore", "", man),
                                         mk_hist("20261203-100000", "restore", "", man)};   // single-title: one game, records without a title id
      auto p = plan_history_clear(one, "", false, true);
      CHECK(p.kept == 1 && p.remove.size() == 2 && p.games_left_empty.empty() && std::find(p.remove.begin(), p.remove.end(), one[2].name) == p.remove.end()); }
    CHECK(plan_history_clear({}, "", true, true).remove.empty() && history_empty_warning_text(plan_history_clear({}, "", true, true), "x", true, {}).empty());
    { auto p = plan_history_clear(h, A, true, true);
      const std::string t = history_clear_confirm_text(p, true, "FF I");
      CHECK(t.find("4 records will be deleted") != std::string::npos && t.find("1 record stays") != std::string::npos && t.find("Backups are not touched") != std::string::npos); }

    // files: list newest first, delete only record files in history/
    MemSd hs;
    for (auto& r : h) if (r.parsed) { r.rec.date_utc = "2026"; const std::string text = format_history(r.rec); hs.f[app + "/history/" + r.name] = std::vector<uint8_t>(text.begin(), text.end()); }
    hs.f[app + "/history/" + bad.name] = {'x'};
    hs.f[app + "/history/readme.txt"] = {'x'};                                          // not a record file name: never listed, never deleted
    auto listed = list_history_files(hs.access(), app);
    CHECK(listed.size() == h.size() && listed[0].name == h[0].name && listed.back().name == bad.name && !listed.back().parsed && listed[0].parsed);
    CHECK(listed[0].rec.action == "restore" && listed[0].rec.title_id == B);
    DeleteSummary hsum;
    auto hp = plan_history_clear(listed, "", true, true);
    CHECK(delete_history_files(hs.access(), app, hp.remove, hsum) && hsum.deleted == hp.remove.size() && hsum.failed == 0);
    CHECK(hs.f.size() == 2 && hs.f.count(app + "/history/readme.txt") == 1 && hs.f.count(app + "/history/" + h[3].name) == 1);  // the kept record and readme.txt remain
    DeleteSummary bsum;
    CHECK(!delete_history_files(hs.access(), app, {"../config.json", "readme.txt"}, bsum) && bsum.deleted == 0 && bsum.failed == 2);
}

static void test_dev_version() {
    CHECK(!is_dev_version("1.2.3") && !is_dev_version("0.1.0") && !is_dev_version("10.20.30"));   // stable (scripts/release.sh)
    CHECK(is_dev_version("1.2.3-dev.abc1234") && is_dev_version("0.1.0-dev.abc1234-dirty"));      // scripts/deploy-dev.sh
    CHECK(is_dev_version("0.1.0-local") && is_dev_version("0.0.0-local"));                        // PC preview, ui-build.sh
    CHECK(is_dev_version("1.0.0-diag1") && is_dev_version("1.0.0-rc1"));                          // any pre-release suffix
    CHECK(is_dev_version("") && is_dev_version(nullptr) && is_dev_version("1.2") && is_dev_version("1.2.3.4") && is_dev_version("v1.2.3") && is_dev_version("1.2.x"));
}

static void test_titles() {
    // parse_titles: ids upper-cased, bad entries skipped, names may contain spaces and dashes
    auto t = project::parse_titles("01000ea014150000|FINAL FANTASY;01006B7014156000|FINAL FANTASY II;bad|x;0100AA201415C000|;");
    CHECK(t.size() == 2 && t[0].id == "01000EA014150000" && t[0].name == "FINAL FANTASY" && t[1].name == "FINAL FANTASY II");
    // third field: short name (default: the name)
    CHECK(t[0].short_name == "FINAL FANTASY" && t[1].short_name == "FINAL FANTASY II");
    auto ts = project::parse_titles("01000EA014150000|FINAL FANTASY|FF I;01006B7014156000|FINAL FANTASY II|FF II;0100AA201415C000|V|");
    CHECK(ts.size() == 3 && ts[0].name == "FINAL FANTASY" && ts[0].short_name == "FF I" && ts[1].short_name == "FF II" && ts[2].short_name == "V");
    CHECK(project::title_index_for_id(project::titles()[0].id) == 0);   // the first configured title
    CHECK(project::title_index_for_id("0000000000000001") == -1);
    CHECK(project::parse_titles("").empty());
    CHECK(project::parse_titles("0100AA201415C000|V").size() == 1);
    CHECK(project::title_id_to_number("0100AA001415E000") == 0x0100AA001415E000ULL);
    // the configured titles: never empty, the first is the default, selection is bounds checked
    CHECK(!project::titles().empty() && project::active_title_index() == 0);
    CHECK(project::titles()[0].id == project::kTitleId && project::active_title_id() == project::kTitleId);
    CHECK(project::active_title_id_value() == project::kTitleIdValue);
    const int n = static_cast<int>(project::titles().size());
    project::select_title(n);       // out of range: ignored
    project::select_title(-1);
    CHECK(project::active_title_index() == 0);
    project::select_title(n - 1);
    CHECK(project::active_title_index() == n - 1);
    project::select_title(0);
    CHECK(project::multi_title() == (n > 1));
}

// Public Diagnostics: contact e-mail, relay URL/headers/reply mapping (fake HTTP: the live relay is never called), size limit,
// optional parts dropped, new config keys, game status text.
static void test_relay() {
    // e-mail validation
    CHECK(valid_contact_email("user@users.noreply.github.com") && valid_contact_email("a@b"));
    CHECK(!valid_contact_email("") && !valid_contact_email("@") && !valid_contact_email("a@") && !valid_contact_email("@b"));
    CHECK(!valid_contact_email("a@b@c") && !valid_contact_email("no-at-sign") && !valid_contact_email("a b@c.d"));
    CHECK(!valid_contact_email("a@b.d\r\nBcc: x@y.z") && !valid_contact_email("a@b.d\n") && !valid_contact_email("a\t@b.d"));
    CHECK(!valid_contact_email("a\"@b.d") && !valid_contact_email("a\\@b.d") && !valid_contact_email("\xC3\xA4@b.d"));
    CHECK(valid_contact_email(std::string(100, 'a') + "@" + std::string(19, 'b')) && !valid_contact_email(std::string(100, 'a') + "@" + std::string(20, 'b')));
    CHECK(strip_header_text(" a\r\nX-Evil: 1\t ") == "aX-Evil: 1" && strip_header_text(std::string(500, 'x'), 10).size() == 10);
    // URL policy
    CHECK(relay_url_ok("https://ffsm-diag-relay.yurigm1.workers.dev/") && relay_url_ok("http://127.0.0.1:8097/") && relay_url_ok("http://localhost/x"));
    CHECK(!relay_url_ok("http://example.com/") && !relay_url_ok("ftp://x") && !relay_url_ok("") && !relay_url_ok("https://") && !relay_url_ok("http://127.0.0.1.evil.com/"));
    // headers and body
    const std::vector<uint8_t> zip = {'P', 'K', 3, 4, 'x'};
    auto hdr = [](const HttpRequest& r, const std::string& k) { for (auto& h : r.headers) if (h.first == k) return h.second; return std::string("<none>"); };
    HttpRequest rq = build_relay_request("https://r/", "sig", "demosm", "1.0.0", "me@users.noreply.github.com", zip);
    CHECK(rq.method == "POST" && rq.url == "https://r/" && rq.body == std::string("PK\x03\x04x"));
    CHECK(hdr(rq, "Content-Type") == "application/zip" && hdr(rq, "X-App-ID") == "demosm" && hdr(rq, "X-App-Version") == "1.0.0");
    CHECK(hdr(rq, "X-App-Signature") == "sig" && hdr(rq, "X-Report-Email") == "me@users.noreply.github.com");
    rq = build_relay_request("https://r/", "sig", "demosm", "1.0.0", "", zip);
    CHECK(hdr(rq, "X-Report-Email") == "<none>");  // no e-mail, no header
    rq = build_relay_request("https://r/", "s\r\nX-A: b", "id\nX", "1\r.0", "bad\r\nBcc: a@b.c", zip);
    CHECK(hdr(rq, "X-Report-Email") == "<none>" && hdr(rq, "X-App-Signature") == "sX-A: b" && hdr(rq, "X-App-ID") == "idX" && hdr(rq, "X-App-Version") == "1.0");
    for (auto& h : rq.headers) CHECK(h.second.find('\r') == std::string::npos && h.second.find('\n') == std::string::npos);
    // reply mapping
    long status = 200; std::string body = "{\"ok\":true,\"file\":\"diag-demosm-1.0.0-2026.zip\"}", err; int calls = 0; HttpRequest seen;
    HttpFn fake = [&](const HttpRequest& r) { ++calls; seen = r; HttpResponse x; x.status = status; x.body = body; x.error = err; return x; };
    RelayReply r = relay_send(fake, "https://r/", "sig", "demosm", "1.0.0", "me@users.noreply.github.com", zip);
    CHECK(r.ok && r.status == 200 && r.file == "diag-demosm-1.0.0-2026.zip" && r.message.find("diag-demosm-1.0.0-2026.zip") != std::string::npos && calls == 1);
    CHECK(seen.method == "POST" && hdr(seen, "X-Report-Email") == "me@users.noreply.github.com");
    status = 403; r = relay_send(fake, "https://r/", "sig", "a", "1", "", zip); CHECK(!r.ok && r.status == 403 && r.message.find("403") != std::string::npos);
    status = 413; r = relay_send(fake, "https://r/", "sig", "a", "1", "", zip); CHECK(!r.ok && r.message.find("413") != std::string::npos);
    status = 500; r = relay_send(fake, "https://r/", "sig", "a", "1", "", zip); CHECK(!r.ok && r.message.find("500") != std::string::npos);
    status = 400; r = relay_send(fake, "https://r/", "sig", "a", "1", "", zip); CHECK(!r.ok && r.message.find("400") != std::string::npos);
    status = 0; err = "could not resolve host"; r = relay_send(fake, "https://r/", "sig", "a", "1", "", zip); CHECK(!r.ok && r.message.find("could not resolve host") != std::string::npos);
    calls = 0; r = relay_send(fake, "http://example.com/", "sig", "a", "1", "", zip); CHECK(!r.ok && calls == 0);  // never sent over plain http
    // size limit: exactly 25 MB is too much, one byte less fits; an oversized zip is not even posted
    CHECK(relay_fits(kRelayMaxBytes - 1) && !relay_fits(kRelayMaxBytes) && !relay_fits(kRelayMaxBytes + 1));
    status = 200; calls = 0;
    r = relay_send(fake, "https://r/", "sig", "a", "1", "", std::vector<uint8_t>(kRelayMaxBytes, 'P'));
    CHECK(!r.ok && r.status == 413 && calls == 0);
    // optional parts dropped first
    std::vector<DiagFile> files = {{"info.txt", {1}}, {"crash_reports/a.log", {2}}, {"saves/slot01", {3}}, {"saves/0100/x", {4}}, {"album/1.jpg", {5}}, {"app.log", {6}}, {"saves_notes.txt", {7}}};
    CHECK(drop_optional_files(files) == 3 && files.size() == 4 && files[0].zip_name == "info.txt" && files[3].zip_name == "saves_notes.txt");
    CHECK(drop_optional_files(files) == 0);
    CHECK(diag_sd_rel_path("diag-1.zip") == "diagnostics/diag-1.zip");
    // config keys: parse, defaults, validation, round trip through set_key_in_json
    Config c; std::string e2;
    CHECK(parse_config("{}", c, e2) && c.diag_contact_email.empty() && c.diag_relay_url.empty() && c.diag_relay_signature.empty() && !c.use_github());
    CHECK(c.relay_url() == project::kDiagRelayUrl && c.relay_signature() == project::kDiagRelaySignature);
    CHECK(parse_config("{\"diag_contact_email\":\"me@users.noreply.github.com\",\"diag_relay_url\":\"http://127.0.0.1:9/\",\"diag_relay_signature\":\"s1\"}", c, e2));
    CHECK(c.diag_contact_email == "me@users.noreply.github.com" && c.relay_url() == "http://127.0.0.1:9/" && c.relay_signature() == "s1" && c.warnings.empty());
    CHECK(parse_config("{\"diag_contact_email\":\"not an email\"}", c, e2) && c.diag_contact_email.empty() && c.warnings.size() == 1);
    CHECK(parse_config("{\"diag_relay_url\":\"http://evil.example/\"}", c, e2) && c.relay_url() == project::kDiagRelayUrl && c.warnings.size() == 1);
    CHECK(parse_config("{\"github_repo\":\"a/b\"}", c, e2) && !c.use_github());   // repo alone: still the relay
    CHECK(parse_config("{\"github_token\":\"t\"}", c, e2) && !c.use_github());
    CHECK(parse_config("{\"github_repo\":\"a/b\",\"github_token\":\"t\"}", c, e2) && c.use_github());
    {
        std::string out;
        CHECK(set_key_in_json("{\"save_mode\": \"safe\"}", "diag_contact_email", "\"me@users.noreply.github.com\"", out, e2) && parse_config(out, c, e2) && c.diag_contact_email == "me@users.noreply.github.com" && c.save_mode_set);
        std::string cleared;
        CHECK(set_key_in_json(out, "diag_contact_email", "\"\"", cleared, e2) && parse_config(cleared, c, e2) && c.diag_contact_email.empty());  // cleared
    }
    // game status text: installed, not installed, query failed (unknown), save unknown
    TitleStatus a; a.name = "FF I"; a.id = "0100921016830000"; a.install_known = true;
    a.install.base = true; a.install.storage = "SD Card"; a.install.base_version = 0; a.install.update = true; a.install.update_version = 65536;
    a.save_state = 1; a.save_files = 12; a.save_bytes = 480 * 1024;
    TitleStatus b; b.name = "FF II"; b.id = "01009B8016832000"; b.install_known = true; b.install.base = true; b.install.storage = "NAND/eMMC"; b.save_state = 0;
    TitleStatus d; d.name = "FF III"; d.id = "0100C46016834000"; d.install_known = true; d.save_state = 0;
    TitleStatus u; u.name = "FF IV"; u.id = "0100000000000001";   // everything unknown
    const std::string st = format_title_status({a, b, d, u});
    CHECK(st.find("=== Supported Titles Status ===\n[FF I - 0100921016830000]\n") == 0);
    CHECK(st.find("  Base installed: YES (Storage: SD Card, Version: 0)\n  Update Title ID: 0100921016830800\n  Update installed: YES (Version: 65536)\n  DLCs installed: None\n  Save data present: YES (12 files, 480 KB)\n") != std::string::npos);
    CHECK(st.find("[FF II - 01009B8016832000]\n  Base installed: YES (Storage: NAND/eMMC, Version: 0)\n  Update Title ID: 01009B8016832800\n  Update installed: NO\n") != std::string::npos);
    CHECK(st.find("[FF III - 0100C46016834000]\n  Base installed: NO\n  Save data present: NO\n") != std::string::npos);
    CHECK(st.find("[FF IV - 0100000000000001]\n  Base installed: unknown\n  Save data present: unknown\n") != std::string::npos);
}

int main(int argc, char** argv) {
    mkdir_build_host();
    test_dev_version();
    test_manage();
    test_titles();
    test_diag_titles();
    test_history_labels();
    test_history_titles();
    test_summary_and_history();
    test_album_and_flags();
    test_upload_pieces();
    test_relay();
    test_reports();
    if (argc > 1) {
        test_apply(argv[1]);
        test_entries_and_modded(argv[1]);
    } else {
        std::printf("note: no fixture dir given, the engine tests on real files were skipped\n");
    }
    std::printf(fails ? "%d FAILED\n" : "test_framework OK (0 failures)\n", fails);
    return fails ? 1 : 0;
}
