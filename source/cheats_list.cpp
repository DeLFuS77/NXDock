// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "cheats_list.hpp"

#include <yyjson.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace nxdock {

std::string CheatsAsk(const std::vector<std::pair<unsigned long long, unsigned>>& games) {
    std::string out = "{\"games\":[";
    out.reserve(out.size() + games.size() * 56 + 2);
    char item[72];
    for (size_t i = 0; i < games.size(); i++) {
        std::snprintf(item, sizeof(item), "%s{\"titleId\":\"%016llX\",\"version\":%u}", i ? "," : "", games[i].first, games[i].second);
        out += item;
    }
    return out + "]}";
}

bool ReadCheatsOfGames(const std::string& json, CheatsOfGames& out) {
    out.clear();
    yyjson_doc* doc = yyjson_read(json.data(), json.size(), 0);
    if (!doc) return false;
    yyjson_val* games = yyjson_obj_get(yyjson_doc_get_root(doc), "games");
    const bool ok = yyjson_is_arr(games);
    size_t i, n;
    yyjson_val* v;
    yyjson_arr_foreach(games, i, n, v) {
        const char* id = yyjson_get_str(yyjson_obj_get(v, "titleId"));
        if (!id || std::strlen(id) != 16) continue;
        char* stop = nullptr;
        const unsigned long long app = std::strtoull(id, &stop, 16);
        if (!app || *stop) continue;
        GameCheats g;
        g.count = std::max(0, yyjson_get_int(yyjson_obj_get(v, "cheats")));
        yyjson_val* others = yyjson_obj_get(v, "others");
        size_t j, m;
        yyjson_val* o;
        yyjson_arr_foreach(others, j, m, o) g.other = std::max(g.other, unsigned(yyjson_get_uint(o)));
        if (g.count > 0 || yyjson_arr_size(others) > 0) out[app] = g;
    }
    yyjson_doc_free(doc);
    return ok;
}

std::vector<int> CheatsFirst(const std::vector<unsigned long long>& games, const CheatsOfGames& known) {
    std::vector<int> group[3];
    for (int i = 0; i < int(games.size()); i++) {
        const auto it = known.find(games[size_t(i)]);
        group[it == known.end() ? 2 : it->second.Has() ? 0 : 1].push_back(i);
    }
    std::vector<int> out;
    out.reserve(games.size());
    for (const auto& g : group) out.insert(out.end(), g.begin(), g.end());
    return out;
}

} // namespace nxdock
