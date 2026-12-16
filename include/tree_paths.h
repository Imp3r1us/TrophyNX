#pragma once
/// @file tree_paths.h
/// Rule paths as a trie, shared by the readers that build only what the rules can reach (live module, small
/// heap): SGB (Hades), JSON. A value's place in the trie is a PathSet; childOf() gives its children's.
/// "[*]" = every value of a container; a node where a path ends, or that a path continues from with an index /
/// [Field=value] selector, is kept whole (its count and selectors need every child).
#include "byml.h"
#include <algorithm>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

struct PathTrie {
    struct Node {
        std::map<std::string, int> kids;
        int star = -1;           ///< "[*]"
        bool whole = false;      ///< a path ends here, or continues with an index / [Field=value]: keep it all
        /// Refined mode only (build(paths, true)): an index / [Field=value] selector no longer keeps the whole container.
        std::vector<int> sel;                       ///< [Field=value] children, applied to every element (with `star`)
        std::map<std::string, int> selByField;      ///< selector field -> its child in `sel`
        std::map<long, int> idx;                    ///< [N]: element N's child
        bool positional = false;                    ///< has `idx`: elements nobody needs stay as null placeholders
    };
    std::vector<Node> nodes;
    int newNode() { nodes.push_back(Node()); return (int)nodes.size() - 1; }
    /// [Field=value] / [N] / [=value] with `refine`: the container keeps only what the selector reads and the path
    /// continues with (the field, the rest of the path), elements by position kept as placeholders where needed.
    bool insertRefined(const std::vector<std::string>& atoms, size_t k, int cur, int parent) {
        if (k == atoms.size()) { nodes[cur].whole = true; return true; }
        const std::string& a = atoms[k];
        if (a[0] != '[' || a == "[*]") return insertRefined(atoms, k + 1, child(cur, a), cur);
        size_t eq = a.find('=');
        if (a.size() > 3 && a[1] == '@' && eq != std::string::npos) {   // [@Keys=X]: parallel lists, both kept whole
            if (cur != parent) nodes[child(parent, a.substr(2, eq - 2))].whole = true;
            nodes[cur].whole = true;
            return true;
        }
        std::string sel = a.substr(1, a.size() - 2);
        size_t e2 = sel.find('=');
        if (e2 == std::string::npos) {   // [N]
            char* end = nullptr;
            long n = strtol(sel.c_str(), &end, 10);
            if (sel.empty() || !end || *end || n < 0) { nodes[cur].whole = true; return true; }
            auto it = nodes[cur].idx.find(n);
            int c;
            if (it == nodes[cur].idx.end()) { c = newNode(); nodes[cur].idx[n] = c; } else c = it->second;
            nodes[cur].positional = true;
            return insertRefined(atoms, k + 1, c, cur);
        }
        std::string field = sel.substr(0, e2);
        auto have = nodes[cur].selByField.find(field);
        int c;
        if (have == nodes[cur].selByField.end()) { c = newNode(); nodes[cur].selByField[field] = c; nodes[cur].sel.push_back(c); }
        else c = have->second;
        if (field.empty()) { nodes[c].whole = true; return true; }   // [=value]: the elements themselves are compared
        int f = c;   // the field the selector reads ("a.b": a, then b) must be kept
        for (size_t s = 0;;) {
            size_t d = field.find('.', s);
            f = child(f, field.substr(s, d == std::string::npos ? std::string::npos : d - s));
            if (d == std::string::npos) break;
            s = d + 1;
        }
        nodes[f].whole = true;
        if (k + 1 == atoms.size()) { nodes[c].whole = true; return true; }   // the matched elements are the values
        return insertRefined(atoms, k + 1, c, cur);
    }
    int child(int cur, const std::string& a) {
        bool star = a == "[*]";
        int found = star ? nodes[cur].star : -1;
        if (!star) {
            auto it = nodes[cur].kids.find(a);
            if (it != nodes[cur].kids.end()) found = it->second;
        }
        if (found >= 0) return found;
        nodes.push_back(Node());
        int n = (int)nodes.size() - 1;
        if (star) nodes[cur].star = n;
        else nodes[cur].kids[a] = n;
        return n;
    }
    bool build(const std::vector<std::string>& paths, bool refine = false) {
        nodes.assign(1, Node());
        for (const std::string& p : paths) {
            std::vector<std::string> atoms;
            if (!treeSplitPath(p, atoms) || atoms.empty()) return false;
            if (refine) { if (!insertRefined(atoms, 0, 0, 0)) return false; continue; }
            int cur = 0, parent = 0;
            for (const std::string& a : atoms) {
                if (a[0] == '[' && a != "[*]") {   // index / selector: the node it applies to is kept whole
                    size_t eq = a.find('=');
                    if (a.size() > 3 && a[1] == '@' && eq != std::string::npos && cur != parent)   // [@Keys=X]: the sibling list too
                        nodes[child(parent, a.substr(2, eq - 2))].whole = true;
                    break;
                }
                parent = cur;
                cur = child(cur, a);
            }
            nodes[cur].whole = true;
        }
        return true;
    }
};

struct PathSet {   // where a value sits in the trie: the nodes it matches, or "keep everything"
    std::vector<int> at;
    bool full = false;
    bool dead() const { return !full && at.empty(); }
};

inline PathSet childOf(const PathTrie& t, const PathSet& p, const std::string& key) {
    PathSet c;
    if (p.full) { c.full = true; return c; }
    auto add = [&](int n) {
        if (t.nodes[n].whole) c.full = true;
        else if (std::find(c.at.begin(), c.at.end(), n) == c.at.end()) c.at.push_back(n);
    };
    for (int n : p.at) {
        const PathTrie::Node& node = t.nodes[n];
        auto it = node.kids.find(key);
        if (it != node.kids.end()) add(it->second);
        if (node.star >= 0) add(node.star);
        if (c.full) break;
    }
    if (c.full) c.at.clear();
    return c;
}

/// Place of element `index` of a list at place `p`: what "[*]", every [Field=value] selector and "[index]" reach in it.
/// (Without refined selectors this is just the "[*]" child, like childOf(.., "") for a list.)
inline PathSet elemOf(const PathTrie& t, const PathSet& p, long index) {
    PathSet c;
    if (p.full) { c.full = true; return c; }
    auto add = [&](int n) {
        if (t.nodes[n].whole) c.full = true;
        else if (std::find(c.at.begin(), c.at.end(), n) == c.at.end()) c.at.push_back(n);
    };
    for (int n : p.at) {
        const PathTrie::Node& node = t.nodes[n];
        if (node.star >= 0) add(node.star);
        for (int s : node.sel) add(s);
        auto it = node.idx.find(index);
        if (it != node.idx.end()) add(it->second);
        if (c.full) break;
    }
    if (c.full) c.at.clear();
    return c;
}
/// A place that is either of two (a Lua table key such as [3] is element 2 of a list and member "3" of an object).
inline PathSet unionOf(const PathSet& a, const PathSet& b) {
    PathSet c;
    if (a.full || b.full) { c.full = true; return c; }
    c.at = a.at;
    for (int n : b.at) if (std::find(c.at.begin(), c.at.end(), n) == c.at.end()) c.at.push_back(n);
    return c;
}
/// Elements nobody needs must stay as null placeholders (an [index] path counts positions).
inline bool isPositional(const PathTrie& t, const PathSet& p) {
    if (p.full) return false;
    for (int n : p.at) if (t.nodes[n].positional) return true;
    return false;
}
/// Must element `i` of a list at place `p` stay (as a null) although nobody needs it? Only for [index] paths that reach
/// a later element: positions after the last needed index are not kept.
inline bool keepsPlace(const PathTrie& t, const PathSet& p, long i) {
    if (p.full) return false;
    for (int n : p.at) {
        const PathTrie::Node& node = t.nodes[n];
        if (!node.idx.empty() && i < node.idx.rbegin()->first) return true;
    }
    return false;
}
/// Every element of a list at `p` has the same place (no [Field=value] / [index] under it).
inline bool uniformElems(const PathTrie& t, const PathSet& p) {
    if (p.full) return true;
    for (int n : p.at) if (!t.nodes[n].sel.empty() || !t.nodes[n].idx.empty()) return false;
    return true;
}

/// The trie's root place (whole document kept if a path is just "[...]" at the top).
inline PathSet trieRoot(const PathTrie& t) {
    PathSet p;
    if (t.nodes[0].whole) p.full = true;
    else p.at.push_back(0);
    return p;
}
