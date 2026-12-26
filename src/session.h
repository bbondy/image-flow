#pragma once
#include "cli_ops_core.h"
#include <filesystem>
#include <nlohmann/json.hpp>

class Session {
    using Json = nlohmann::json;
    using Path = std::filesystem::path;
    Path project, dir;
    int lock = -1;
    Json log;
    Json studio(Document &doc, const Json &pending = nullptr, bool enforce = true) const;
    Json studioEvent(Document &doc, const Json &request);
    Json knowledge(const Json &pending = nullptr) const;
    Json evaluate(Document &doc, bool enforce, const Json &pending = nullptr) const;
    Json remember(Document &doc, const Json &request);
    Json recall(const Json &request) const;
    Json presence(const Json &request) const;
    Json observe(Document &doc, const Json &request) const;
    Json applyEdit(const std::vector<Operation> &ops, const std::string &author, bool preview,
                   const Json &parts = nullptr, const Json &comparison = nullptr, const Json &work = nullptr);
    Json compare(Document &doc, const Json &request, const Json &pending = nullptr) const;
    Json merge(const Json &request, const Json &work = nullptr);
    Json workspace(Document &doc, const Json &request);
    Json focus(Document &doc, const Json &request, Json board) const;
    Json workBoard(const Json &pending = nullptr) const;
    Json trace(Document &doc, const Json &point) const;
    Path snapshot(int revision) const;
    void publish(Json updated);
    void checkReservations(const Document &before, const Document &after, const std::string &author) const;
    Json commit(Document &doc, Json revision);

  public:
    explicit Session(const Path &path);
    ~Session();
    Session(const Session &) = delete;
    Session &operator=(const Session &) = delete;
    const Json &history() const { return log; }
    Json team(const Json &request);
    Json status() const;
    Document read() const;
    Json edit(const std::vector<Operation> &ops, const std::string &author);
    Json reservations() const;
    Json reserve(const std::string &author, const Json &region, int ttl, int release = -1);
    Json undoAuthor(const std::string &target, const std::string &author);
    Json navigate(const std::string &action, int revision = -1, const std::string &author = "cli");
    void branch(const Path &output, int revision) const;
    void replay(const Path &output, int delay) const;
    void expect(int version) const;
};
int runTeam(const std::vector<std::string> &args);
int runMcp(const std::vector<std::string> &args);
int runSession(const std::vector<std::string> &args);
