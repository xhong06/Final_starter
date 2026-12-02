// src/skills/dep_graph.cpp — YOU IMPLEMENT. Spec §6.2.

#include "skills/dep_graph.h"
#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>
#include <unordered_set>
#include <queue>
#include <algorithm>

bool DepGraph::add_node(const std::string& name) {
    if(adj_.find(name) != adj_.end()) {
        return false;
    } else {
        adj_[name] = std::vector<std::string>();
        return true;
    }
}

bool DepGraph::add_edge(const std::string& from, const std::string& to) {
    auto it = adj_.find(from);
    if(it == adj_.end()) {
        return false;
    } else {
        auto& edges_list = it->second;
        for(const auto& edge : edges_list) {
            if(edge == to) {
                return false; // preventing duplicate edges
            }
        }
        edges_list.push_back(to);
        return true;
    }
}

bool DepGraph::has_node(const std::string& name) const {
    if(adj_.find(name) != adj_.end()) return true;
    else return false;
}

std::size_t DepGraph::node_count() const noexcept {return adj_.size();}

const std::vector<std::string>& DepGraph::requirements(const std::string& name) const {
    // TODO: return the stored list; for an unknown name return a reference
    // to an empty vector that outlives the call (e.g. a function-local
    // static const).
    if(adj_.find(name) != adj_.end()) return adj_.at(name);
    static const std::vector<std::string> kNone;
    return kNone;
}

bool DepGraph::order_from(const std::string& root, std::vector<std::string>* out,
                          std::string* error) const {
    // TODO: DFS with three colors (white / gray = on the current path /
    // black = finished). Spec §6.2 gives the exact error strings, and
    // Appendix D traces the diamond.
    // Clues:
    //  * Keep a vector<string> path of the gray nodes: push_back when a node
    //    turns gray, pop_back when it turns black. When an edge reaches a
    //    gray node x, the cycle is the part of path from x to the end, then
    //    x again. Check yourself with a>b, a>c, c>a: the answer is
    //    "cycle: a -> c -> a" (b is already finished and must not appear).
    //  * Append a node to *out when it turns BLACK (after its requirements),
    //    never when it turns gray.
    //  * Order of checks for each edge: missing node, then gray (cycle),
    //    then white (visit). Black: skip, that is not a cycle.
    //  * Separators are exactly " -> " (space, dash, greater-than, space).
    typedef enum {WHITE, GRAY, BLACK} Color;
    
    std::unordered_map<std::string, Color> colors;
    std::vector<std::string> path;
    


    if(adj_.find(root) == adj_.end()) {
        *error = "unknown: " + root;
        return false;
    }

    colors[root] = GRAY;
    path.push_back(root);

    for(const auto& requirement : adj_.at(root)) {
        if(adj_.find(requirement) == adj_.end()) {
            *error = "missing: " + requirement + " (required by " + root + ")";
            return false;
        }

        if(colors[requirement] == GRAY) {
            // We found a cycle. Build the cycle path from the current path.
            std::string cycle = "cycle: ";
            for (auto p : path) {
                if(p == requirement) {
                    cycle += p;
                    cycle += " -> ";
                    break;
                }
            }
            *error = cycle + requirement;
            return false;
        }

        if(colors[requirement] == WHITE) {
            if(!order_from(requirement, out, error)) {
                return false;
            }
        }

        if(colors[requirement] == BLACK) {
            continue; // requirement was already processed previously; therefore, skip
        }
    }

    colors[root] = BLACK;
    out->push_back(root);
    path.pop_back();

    return true;

}

std::vector<std::string> DepGraph::dependents(const std::string& name) const {
    // TODO: BFS over the reversed edges.
    // Clues:
    //  * Mark `name` itself as seen before you start, so a cycle can't add
    //    it to the result.
    //  * The order is by (distance, name). Easiest: sort each BFS level
    //    alphabetically before appending it. Sorting the whole result by
    //    name alone loses the nearest-first order.
    //  * std::queue<std::pair<std::string, int>> (node, distance) works, or
    //    process one level (a vector) at a time.
    
    std::unordered_map<std::string, std::vector<std::string>> reverse_edges;
    for(const auto& pair : adj_) {
        const std::string& from = pair.first;
        for(const auto& to : pair.second) {
            reverse_edges[to].push_back(from);
        }
    }

    std::queue<std::string> q_list;
    std::unordered_set<std::string> visited;
    std::unordered_map<std::string, int> dist_map;
    std::vector<std::string> result;
    q_list.push(name);
    visited.insert(name);
    dist_map[name] = 0;

    while(!q_list.empty()) {
        std::string current = q_list.front();
        q_list.pop();
        for(const auto& dependent : reverse_edges[current]) {
            if(visited.find(dependent) != visited.end()) {
                continue;
            } else {
                visited.insert(dependent);
                dist_map[dependent] = dist_map[current] + 1;
                q_list.push(dependent);
                result.push_back(dependent);
            }
        }
    }

    std::sort(result.begin(), result.end(), [&](const std::string& a, const std::string& b) {
        if(dist_map[a] != dist_map[b]) { // If the distances of the nodes are different,
            return dist_map[a] < dist_map[b]; // sort by distance: nearest first
        } else { // If the distances are the same,
            return a < b; // sort alphabetically
        }
    });

    return result;
}
