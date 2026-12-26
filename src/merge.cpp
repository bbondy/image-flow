#include "cli_json.h"
#include "session.h"
#include <sstream>
using Json = nlohmann::json;

// All trials read the same locked head. Never retry a failed publication.
Json Session::merge(const Json &request, const Json &work) {
    bool publish = request.value("apply", false), analyze = request.value("analyze", true);
    if (publish && !request.contains("expect")) throw std::runtime_error("Supply expect to publish a merge");
    const auto &parts = request.at("parts");
    if (!parts.is_array() || parts.empty() || parts.size() > (analyze ? 12 : 128))
        throw std::runtime_error("Expected 1..12 parts, or up to 128 with analyze=false");
    std::vector<std::vector<Operation>> batches;
    std::vector<size_t> all;
    for (const auto &part : parts) {
        auto author = part.at("author").get<std::string>(), why = part.at("why").get<std::string>();
        if (author.empty() || author.size() > 256 || why.empty() || why.size() > 2048)
            throw std::runtime_error("Expected an author and reason per part");
        std::istringstream input(part.at("ops").dump());
        auto ops = readJsonOps(input, "ops");
        if (ops.empty()) throw std::runtime_error("Empty part");
        for (auto &op : ops) {
            if (op.params.count("file") || op.params.count("font") || op.params.count("out"))
                throw std::runtime_error("File access is disabled in shared merges");
            for (auto key : {"path", "parent", "source"})
                if (op.params.count(key)) {
                    auto &s = op.params.at(key);
                    if (s != "/" && (s.empty() || s.front() != '@'))
                        throw std::runtime_error("Merge by stable ID");
                }
        }
        all.push_back(batches.size());
        batches.push_back(std::move(ops));
    }
    auto run = [&](const std::vector<size_t> &indices, bool preview) {
        std::vector<Operation> ops;
        Json spans = Json::array();
        for (auto i : indices) {
            const auto &p = parts.at(i);
            spans.push_back({{"author", p.at("author")},
                             {"why", p.at("why")},
                             {"start", ops.size()},
                             {"count", batches[i].size()}});
            ops.insert(ops.end(), batches[i].begin(), batches[i].end());
        }
        return applyEdit(ops, parts.at(indices.front()).at("author"), preview, spans, nullptr, indices.size() == all.size() ? work : Json(nullptr));
    };
    auto trial = [&](const std::vector<size_t> &indices) -> Json {
        try {
            auto view = run(indices, true);
            view["ok"] = true;
            return view;
        } catch (const std::exception &e) {
            return {{"ok", false}, {"error", e.what()}};
        }
    };
    auto result = status();
    result["applied"] = false;
    bool isolated = true;
    if (analyze)
        for (auto i : all) {
            auto one = trial({i});
            isolated &= one.at("ok").get<bool>();
            if (one.contains("impact")) one["impact"].erase("proof");
            one["author"] = parts.at(i).at("author");
            for (auto key : {"before", "rules", "nodes", "knowledge", "head", "version"})
                one.erase(key);
            result["individual"].push_back(std::move(one));
        }
    auto joint = trial(all);
    result.update(joint);
    if (!joint.at("ok").get<bool>()) {
        if (analyze) {
            // Shrink the witness only while reproducing the same failure.
            // Decision errors end in measured values that can vary by subset.
            auto reason = [](const Json &r) {
                auto msg = r.value("error", "");
                if (msg.find("Decision ") == 0)
                    msg.resize(msg.find(" {") == std::string::npos ? msg.size() : msg.find(" {"));
                return msg;
            };
            auto cause = all;
            for (size_t i = cause.size(); i > 0 && cause.size() > 1; --i) {
                auto subset = cause;
                subset.erase(subset.begin() + i - 1);
                if (reason(trial(subset)) == reason(joint)) cause = std::move(subset);
            }
            result["conflict"] = {{"parts", cause}, {"only_together", isolated}};
        }
        return result;
    }
    if (analyze) result["requires_joint_edit"] = !isolated;
    if (publish) {
        result.update(run(all, false));
        result["applied"] = true;
    }
    return result;
}
