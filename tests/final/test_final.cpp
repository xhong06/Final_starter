// tests/final/test_final.cpp — YOUR TEST SUITE (spec §8).
//
// You need at least 20 tests. The 8 examples below are given and count:
//   Memory  (4): heap, lru, bst, ctx
//   Policy  (2): pol x2
//   Skills  (2): graph, index
// Write at least 12 more of your own, covering the list in spec §8.
// Name tests <area>_<what> with the areas heap, lru, bst, ctx, pol, graph,
// index, so the summary groups them.
//
//   ./build/test_final              run everything
//   ./build/test_final lru_         only tests whose names start with lru_
//   ./build/test_final =lru_evicts_least_recently_used    one test, exactly
//   ./build/test_final --list       list test names
//
// If a sanitizer error (ASan/UBSan) aborts the run, the tests after it do
// not run: rerun the failing test alone with =its_name and read the FIRST
// stack frame that is in your own file.
//
// CHECK_EQ(a, b) prints both values when it fails (vectors too), so prefer
// it over CHECK(a == b).
//
// Helpers you can use (tests/test_helpers.h): TempDir, write_text,
// write_skill, FixedPolicy, ScriptedConfirmer, LinesInput, StringOutput,
// parse_ok, args1. ManualClock is in policy/policy.h.

#include "../mini_test.h"
#include "../test_helpers.h"

#include "memory/context_builder.h"
#include "memory/memory_index.h"
#include "memory/memory_store.h"
#include "policy/policies.h"
#include "policy/policy_chain.h"
#include "skills/dep_graph.h"
#include "skills/skill_catalog.h"
#include "skills/skill_index.h"
#include "util/lru_cache.h"
#include "util/min_heap.h"

#include <iostream>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <stdexcept>
#include <random>
#include <numeric>
#include <algorithm>

// =========================================================================
// Memory — 4 examples
// =========================================================================

// Example 1 (heap): items come back smallest first, duplicates included.
TEST(heap_pops_in_order) {
    MinHeap<int> h;
    for (int x : {5, 1, 4, 1, 3}) h.push(x);
    CHECK_EQ(h.size(), std::size_t{5});
    CHECK_EQ(h.top(), 1);
    std::vector<int> got;
    while (!h.empty()) got.push_back(h.pop());
    CHECK_EQ(got, (std::vector<int>{1, 1, 3, 4, 5}));
}

// Example 2 (lru): the least recently USED entry is evicted, and get()
// counts as a use.
TEST(lru_evicts_least_recently_used) {
    LruCache<std::string, int> c(2);
    c.put("a", 1);
    c.put("b", 2);
    REQUIRE(c.get("a") != nullptr);   // "a" is now the most recent
    c.put("c", 3);                    // full: "b" must go
    CHECK(c.contains("a"));
    CHECK(!c.contains("b"));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"c", "a"}));
    CHECK_EQ(c.stats().evictions, std::size_t{1});
}

// HELPER FUNCTIONS FOR BST
std::vector<std::uint64_t> ids_in_order(const MemoryIndex& t) {
    std::vector<std::uint64_t> out;
    t.for_each_in_order([&](const MemoryRecord& r) { out.push_back(r.id); });
    return out;
}

static std::vector<std::uint64_t> in_order_ids(const MemoryIndex& t) {
    std::vector<std::uint64_t> out;
    t.for_each_in_order([&](const MemoryRecord& r) { out.push_back(r.id); });
    return out;
}

// Example 3 (bst): removing a node with two children keeps the tree sorted,
// keeps every other record, and lowers size() by exactly one.
TEST(bst_remove_two_children) {
    MemoryIndex t;
    for (std::uint64_t id : {50, 30, 70, 60, 80}) REQUIRE(t.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    REQUIRE(t.remove(70));
    std::vector<std::uint64_t> ids;
    t.for_each_in_order([&](const MemoryRecord& r) { ids.push_back(r.id); });
    CHECK_EQ(ids, (std::vector<std::uint64_t>{30, 50, 60, 80}));
    CHECK(t.find(70) == nullptr);
    REQUIRE(t.find(80) != nullptr);
    CHECK_EQ(t.find(80)->text, std::string("m80"));
    CHECK_EQ(t.size(), std::size_t{4});
}

// Example 4 (ctx): the worked example in spec §4.4.
TEST(ctx_spec_example) {
    std::vector<ContextItem> items{
        {Role::System, 10, false},     // 0  protected
        {Role::User, 10, false},       // 1
        {Role::Assistant, 10, false},  // 2  dropped 3rd (oldest assistant)
        {Role::Tool, 10, false},       // 3  dropped 1st
        {Role::Assistant, 10, false},  // 4
        {Role::Tool, 10, false},       // 5  dropped 2nd
        {Role::User, 10, false},       // 6  recent: protected
        {Role::Assistant, 10, false}}; // 7  recent: protected
    ContextPlan p = select_context(items, 50, 2);
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 1, 4, 6, 7}));
    CHECK_EQ(p.total_tokens, std::size_t{50});
    CHECK(!p.over_budget);
}

// =========================================================================
// Policy — 2 examples
// =========================================================================

// Example 5 (pol): the sliding window. A request exactly `window` seconds
// after an allowed one no longer counts it.
TEST(pol_rate_limit_window_boundary) {
    ManualClock clock(100);
    RateLimitPolicy p(2, 10.0, clock);   // at most 2 per 10 s
    CommandRequest req;
    req.program = "ls";
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 100
    clock.advance(1);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 101
    clock.advance(1);
    CHECK(p.evaluate(req).kind == Decision::Kind::Deny);    // t = 102: two in the window
    clock.advance(8);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 110: 100 has left (110 - 100 = 10)
    CHECK(p.tracked() <= 2u);
}

// Example 6 (pol): first Deny wins and later policies are not asked; with no
// Deny, the FIRST Ask is returned unchanged.
TEST(pol_chain_first_deny_stops_first_ask_wins) {
    auto ask1 = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask1");
    auto ask2 = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask2");
    PolicyChain chain;
    REQUIRE(chain.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "ok")));
    REQUIRE(chain.add(std::move(ask1)));
    REQUIRE(chain.add(std::move(ask2)));
    CommandRequest req;
    req.program = "git";
    Decision d = chain.evaluate(req);
    CHECK(d.kind == Decision::Kind::Ask);
    CHECK_EQ(d.policy, std::string("ask1"));

    auto deny = std::make_unique<FixedPolicy>(Decision::Kind::Deny, "no");
    auto after = std::make_unique<FixedPolicy>(Decision::Kind::Allow, "after");
    FixedPolicy* after_ptr = after.get();   // still valid: the chain owns it now
    REQUIRE(chain.add(std::move(deny)));
    REQUIRE(chain.add(std::move(after)));
    d = chain.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("no"));
    CHECK_EQ(after_ptr->calls, 0);     // never evaluated: the chain stopped at the Deny
}

// =========================================================================
// Skills — 2 examples
// =========================================================================

// Graph helper function
static DepGraph make_graph(const std::vector<std::string>& nodes,
                           const std::vector<std::pair<std::string, std::string>>& edges) {
    DepGraph g;
    for (const auto& n : nodes) g.add_node(n);
    for (const auto& e : edges) g.add_edge(e.first, e.second);
    return g;
}

// Example 7 (graph): post-order load order, and a cycle message that lists
// only the nodes still on the DFS path (b is already finished).
TEST(graph_order_and_cycle_message) {
    DepGraph g;
    for (const char* n : {"a", "b", "c", "d"}) g.add_node(n);
    g.add_edge("a", "b");   // a requires b
    g.add_edge("a", "c");
    g.add_edge("b", "d");
    g.add_edge("c", "d");   // diamond: d is reached twice, but it is not a cycle
    std::vector<std::string> order;
    std::string error;
    REQUIRE(g.order_from("a", &order, &error));
    CHECK_EQ(order, (std::vector<std::string>{"d", "b", "c", "a"}));

    g.add_edge("c", "a");   // now a -> c -> a is a cycle
    CHECK(!g.order_from("a", &order, &error));
    CHECK_EQ(error, std::string("cycle: a -> c -> a"));
}

// Example 8 (index): rank by number of distinct query words; ties go to the
// smaller doc id.
TEST(index_ranking_and_ties) {
    SkillIndex ix;
    ix.add(0, "format numbers");
    ix.add(1, "csv report with table and numbers");
    ix.add(2, "table format");
    ix.add(3, "unrelated");
    CHECK_EQ(ix.search("csv table numbers", 10), (std::vector<std::size_t>{1, 0, 2}));
    CHECK_EQ(ix.search("format table", 1), (std::vector<std::size_t>{2}));
    REQUIRE(ix.postings("numbers") != nullptr);
    CHECK_EQ(*ix.postings("numbers"), (std::vector<std::size_t>{0, 1}));
}

// =========================================================================
// Your tests (at least 12 more). Spec §8 lists what they must cover.
// =========================================================================


//========================================
// MORE HEAP TESTS
//========================================
TEST(heap_top_on_empty) {
    MinHeap<int> h;
    CHECK(h.empty());
    
    // Expected error when using top() on an empty heap
    bool threw1 = false;
    try {
        h.top();
    } catch (const std::out_of_range&) {
        threw1 = true;
    }
    REQUIRE(threw1);

    // Expected error when popping an empty heap
    MinHeap<int> h2;
    bool threw2 = false;
    try {
        h2.pop();
    } catch (const std::out_of_range&) {
        threw2 = true;
    }
    REQUIRE(threw2);

    // Expected error when popping a heap past its empty-point
    MinHeap<int> h3;
    h3.push(73);
    h3.pop();
    bool threw3 = false;
    try {
        h3.pop();
    } catch (const std::out_of_range&) {
        threw3 = true;
    }
    REQUIRE(threw3);
}

TEST(heap_k_is_0) {
    std::vector<int> items = {5, 1, 4, 2, 3};
    std::vector<int> result = top_k(items, 0);
    CHECK_EQ(result, std::vector<int>{});
    
}

TEST(heap_k_greater_than_n) {
    std::vector<int> items = {5, 1, 4, 2, 3};
    std::vector<int> result = top_k(items, 10);
    CHECK_EQ(result, (std::vector<int>{5,4,3,2,1}));
    
}

TEST(heap_random_vs_sort) {
    std::vector<int> items(100000);
    std::mt19937 rng(42);
    std::uniform_int_distribution<int> dist(0, 1000000);
    for (int i = 0; i < 100000; i++) {
        int x = dist(rng);
        items[i] = x;
    }
    std::vector<int> copy = items;
    auto t0 = std::chrono::steady_clock::now();
    std::vector<int> result = top_k(items, 10);
    auto t1 = std::chrono::steady_clock::now();
    double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    std::cout << "top_k(k=10): " << ms << " ms\n";
    
    auto t2 = std::chrono::steady_clock::now();
    std::sort(copy.begin(), copy.end(), std::greater<int>());
    copy.resize(10);
    auto t3 = std::chrono::steady_clock::now();
    double ms2 = std::chrono::duration<double, std::milli>(t3 - t2).count();
    std::cout << "std::sort: " << ms2 << " ms\n";
    CHECK_EQ(result, copy);
}

//========================================
// MORE LRU TESTS
//========================================

TEST(lru_erases) {
    LruCache<std::string, int> c(3);
    c.put("c", 3);
    c.put("b", 2);
    c.put("a", 1);                    
    REQUIRE(c.contains("a"));
    c.erase("a");
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"b", "c"}));

    c.put("a", 1);
    REQUIRE(c.contains("b"));
    c.erase("b");
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"a", "c"}));
    
    c.put("b", 2);
    REQUIRE(c.contains("c"));
    c.erase("c");
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"b", "a"}));
    
}

TEST(lru_erase_only) {
    LruCache<std::string, int> c(1);
    c.put("c", 3);           
    REQUIRE(c.contains("c"));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"c"}));
    CHECK(c.erase("c"));
    CHECK(!(c.erase("c")));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{}));
    c.put("c", 3);
    REQUIRE(c.contains("c"));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"c"}));
    
}

TEST(lru_capacities) {
    LruCache<std::string, int> c(0);
    c.put("c", 3);
    c.put("b", 2);
    c.put("a", 1);                    
    REQUIRE(!(c.contains("c")));
    REQUIRE(!(c.contains("b")));
    REQUIRE(!(c.contains("a")));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{}));
    CHECK_EQ(c.size(), std::size_t{0});
    CHECK_EQ(c.capacity(), std::size_t{0});

    LruCache<std::string, int> c1(1);
    c1.put("c", 3);
    REQUIRE((c1.contains("c")));
    c1.put("b", 2);
    c1.put("a", 1);                    
    REQUIRE(!(c1.contains("c")));
    REQUIRE(!(c1.contains("b")));
    REQUIRE((c1.contains("a")));
    CHECK_EQ(c1.stats().evictions, std::size_t{2});
    CHECK_EQ(c1.keys_mru_to_lru(), (std::vector<std::string>{"a"}));
    CHECK_EQ(c1.size(), std::size_t{1});
    CHECK_EQ(c1.capacity(), std::size_t{1});
}

TEST(lru_get_refresh_recency) {
    LruCache<std::string, int> c(3);
    c.put("a", 1);
    c.put("b", 3);
    c.put("c", 5);
    CHECK_EQ(c.size(), std::size_t{3});
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"c", "b", "a"}));
    const int* val = c.get("a");
    CHECK_EQ(*val, 1);   
    c.put("d", 7);
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"d", "a", "c"}));
    
}

TEST(lru_update_key_val) {
    LruCache<std::string, int> c(2);
    c.put("b", 2);  
    c.put("a", 1);
    CHECK_EQ(c.size(), std::size_t{2});
    const int* val = c.get("a");
    CHECK_EQ(*val, 1);   
    c.put("a", 3);      
    val = c.get("a");             
    CHECK_EQ(c.size(), std::size_t{2});
    CHECK_EQ(*val, 3);
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"a", "b"}));
    CHECK_EQ(c.stats().evictions, std::size_t{0});
}

TEST(lru_stats_counts) {
    LruCache<std::string, int> c(2);
    c.put("a", 1);
    c.put("b", 2);
    c.get("a");
    c.get("z");
    c.put("c", 3);
    c.get("b");
    CHECK_EQ(c.stats().hits, std::size_t{1});
    CHECK_EQ(c.stats().evictions, std::size_t{1});
    CHECK_EQ(c.stats().misses, std::size_t{2});
    c.put("a", 3); 
    CHECK_EQ(c.stats().hits, std::size_t{1});
    CHECK_EQ(c.stats().evictions, std::size_t{1});
    CHECK_EQ(c.stats().misses, std::size_t{2});
}

TEST(lru_contains_no_side_effects) {
    LruCache<std::string, int> c(2);
    c.put("a", 1);
    c.put("b", 2);
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"b","a"}));
    CHECK_EQ(c.stats().hits, std::size_t{0});
    CHECK_EQ(c.stats().evictions, std::size_t{0});
    CHECK_EQ(c.stats().misses, std::size_t{0});
    REQUIRE((c.contains("a")));
    CHECK_EQ(c.stats().hits, std::size_t{0});
    CHECK_EQ(c.stats().evictions, std::size_t{0});
    CHECK_EQ(c.stats().misses, std::size_t{0});
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"b","a"}));
    REQUIRE(!(c.contains("z")));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"b","a"}));
    c.put("z", 2);
    REQUIRE((c.contains("z")));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"z","b"}));

}

TEST(lru_clear_then_reuse) {
    LruCache<std::string, int> c(3);
    c.put("a", 1);
    c.put("b", 2);
    c.put("z", 3);
    CHECK_EQ(c.size(), std::size_t{3});
    CHECK_EQ(c.capacity(), std::size_t{3});
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"z","b","a"}));
    CHECK_EQ(c.stats().hits, std::size_t{0});
    CHECK_EQ(c.stats().evictions, std::size_t{0});
    CHECK_EQ(c.stats().misses, std::size_t{0});
    c.clear();
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{}));
    CHECK_EQ(c.stats().hits, std::size_t{0});
    CHECK_EQ(c.stats().evictions, std::size_t{0});
    CHECK_EQ(c.stats().misses, std::size_t{0});
    CHECK_EQ(c.capacity(), std::size_t{3});
    CHECK_EQ(c.size(), std::size_t{0});
    c.put("a", 1);
    c.put("b", 2);
    c.put("z", 3);
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"z","b","a"}));

}

//========================================
// MORE BST TESTS
//========================================

TEST(bst_insert_find_duplicate) {
    MemoryIndex t;
    for (std::uint64_t id : {50, 30, 70, 60, 80, 40, 45}) REQUIRE(t.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    CHECK_EQ(t.size(), std::size_t{7});
    std::vector<std::uint64_t> ids;
    t.for_each_in_order([&](const MemoryRecord& r) { ids.push_back(r.id); });
    CHECK_EQ(ids, (std::vector<std::uint64_t>{30, 40, 45, 50, 60, 70, 80}));
    for (std::uint64_t id : {30, 40, 45, 50, 60, 70, 80}) {
        const MemoryRecord* r = t.find(id);
        REQUIRE(r != nullptr);
        CHECK_EQ(r->id, id);
    }
    CHECK(t.find(55) == nullptr);
    CHECK_EQ(t.find(45)->text, std::string("m45"));
    REQUIRE(!(t.insert(MemoryRecord{30, "m30"})));
    CHECK_EQ(t.size(), std::size_t{7});
}

TEST(bst_in_order_sorted) {
    MemoryIndex t;
    std::vector<std::uint64_t> ids(200);
    std::iota(ids.begin(),ids.end(), std::uint64_t{1});
    std::vector<std::uint64_t> expected(200);
    std::iota(expected.begin(),expected.end(), std::uint64_t{1});
    std::mt19937 rng(42);
    std::shuffle(ids.begin(),ids.end(), rng);

    for (std::uint64_t id : ids) REQUIRE(t.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    CHECK_EQ(t.size(), std::size_t{200});
    std::vector<std::uint64_t> ids_ordered;
    t.for_each_in_order([&](const MemoryRecord& r) { ids_ordered.push_back(r.id); });
    CHECK_EQ(ids_ordered, expected);
    
}

TEST(bst_height_hand_drawn) {
    MemoryIndex t0;
    CHECK_EQ(t0.height(), std::size_t{0});
    
    MemoryIndex t1;
    for (std::uint64_t id : {50}) REQUIRE(t1.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    CHECK_EQ(t1.height(), std::size_t{1});
    
    MemoryIndex t2;
    for (std::uint64_t id : {50, 30, 70, 60, 80, 40, 20}) REQUIRE(t2.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    CHECK_EQ(t2.height(), std::size_t{3});
    
    MemoryIndex t3;
    for (std::uint64_t id : {50, 30, 70, 60, 65}) REQUIRE(t3.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    CHECK_EQ(t3.height(), std::size_t{4});
}

TEST(bst_remove_three_cases) {
    MemoryIndex t;
    for (std::uint64_t id : {50, 30, 70, 20, 40, 60, 80}) REQUIRE(t.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    CHECK_EQ(t.size(), std::size_t{7});
    std::vector<std::uint64_t> ids;
    t.for_each_in_order([&](const MemoryRecord& r) { ids.push_back(r.id); });
    CHECK_EQ(ids, (std::vector<std::uint64_t>{20, 30, 40, 50, 60, 70, 80}));
    
    REQUIRE(t.remove(20));
    REQUIRE(t.find(20) == nullptr);
    CHECK_EQ(t.size(), std::size_t{6});
    CHECK_EQ(in_order_ids(t), (std::vector<std::uint64_t>{30, 40, 50, 60, 70, 80}));
    
    REQUIRE(t.remove(30));
    REQUIRE(t.find(30) == nullptr);
    CHECK_EQ(in_order_ids(t), (std::vector<std::uint64_t>{40, 50, 60, 70, 80}));
    CHECK_EQ(t.size(), std::size_t{5});

    REQUIRE(t.remove(70));
    REQUIRE(t.find(70) == nullptr);
    CHECK_EQ(in_order_ids(t), (std::vector<std::uint64_t>{40, 50, 60, 80}));
    CHECK_EQ(t.size(), std::size_t{4});

    REQUIRE(t.remove(50));
    REQUIRE(t.find(50) == nullptr);
    CHECK_EQ(in_order_ids(t), (std::vector<std::uint64_t>{40, 60, 80}));
    CHECK_EQ(t.size(), std::size_t{3});
}

TEST(bst_remove_missing_and_empty) {
    MemoryIndex t;
    for (std::uint64_t id : {50, 30, 70, 20, 40, 60, 80}) REQUIRE(t.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    CHECK_EQ(t.size(), std::size_t{7});
    std::vector<std::uint64_t> ids;
    t.for_each_in_order([&](const MemoryRecord& r) { ids.push_back(r.id); });
    CHECK_EQ(ids, (std::vector<std::uint64_t>{20, 30, 40, 50, 60, 70, 80}));
    
    REQUIRE(!(t.remove(999)));
    CHECK_EQ(t.size(), std::size_t{7});

    for (std::uint64_t id : {50, 30, 70, 20, 40, 60, 80}) {
        REQUIRE(t.remove(id));
        REQUIRE(t.find(id) == nullptr);
    }

    CHECK_EQ(t.size(), std::size_t{0});
    CHECK_EQ(t.height(), std::size_t{0});
    CHECK_EQ(in_order_ids(t), (std::vector<std::uint64_t>{}));
    
    for (std::uint64_t id : {50, 30, 70, 20, 40, 60, 80}) REQUIRE(t.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    CHECK_EQ(t.size(), std::size_t{7});

    t.clear();
    CHECK_EQ(t.size(), std::size_t{0});

    REQUIRE(t.insert(MemoryRecord{100, "m" + std::to_string(100)}));
    CHECK_EQ(t.size(), std::size_t{1});
}

TEST(bst_height_sequential_vs_shuffled) {
    MemoryIndex t;
    std::vector<std::uint64_t> ids(1000);
    std::iota(ids.begin(),ids.end(), std::uint64_t{1});
    for (std::uint64_t id : ids) REQUIRE(t.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    CHECK_EQ(t.size(), std::size_t{1000});
    CHECK_EQ(t.height(), std::size_t{1000});
    std::cout << "Tree A height: " << t.height() << "\n";

    MemoryIndex t2;
    std::vector<std::uint64_t> ids2(1000);
    std::iota(ids2.begin(),ids2.end(), std::uint64_t{1});
    std::mt19937 rng(42);
    std::shuffle(ids2.begin(),ids2.end(), rng);
    for (std::uint64_t id : ids2) REQUIRE(t2.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    CHECK_EQ(t2.size(), std::size_t{1000});
    CHECK(t2.height() < std::size_t{100});
    std::cout << "Tree B height: " << t2.height() << "\n";   
}

//========================================
// MORE CONTEXT TESTS
//========================================

TEST(ctx_drop_order) {
    std::vector<ContextItem> items{
        {Role::User, 10, false},       // 0  protected
        {Role::Assistant, 10, false},  // 1
        {Role::Tool, 10, false},       // 2  
        {Role::User, 10, false},       // 3  
        {Role::Assistant, 10, false},  // 4
        {Role::Tool, 10, false},       // 5  
        {Role::User, 10, false},       // 6  recent: protected
    };
    ContextPlan p = select_context(items, 70, 1);
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 1, 2, 3, 4, 5, 6}));
    CHECK_EQ(p.total_tokens, std::size_t{70});
    CHECK(!p.over_budget);


    ContextPlan p2 = select_context(items, 50, 1);
    CHECK_EQ(p2.keep, (std::vector<std::size_t>{0, 1, 3, 4, 6}));
    CHECK_EQ(p2.total_tokens, std::size_t{50});
    CHECK(!p2.over_budget);

    ContextPlan p3 = select_context(items, 30, 1);
    CHECK_EQ(p3.keep, (std::vector<std::size_t>{0, 3, 6}));
    CHECK_EQ(p3.total_tokens, std::size_t{30});
    CHECK(!p3.over_budget);

    ContextPlan p4 = select_context(items, 15, 1);
    CHECK_EQ(p4.keep, (std::vector<std::size_t>{6}));
    CHECK_EQ(p4.total_tokens, std::size_t{10});
    CHECK(!p4.over_budget);

    ContextPlan p5 = select_context(items, 5, 1);
    CHECK_EQ(p5.keep, (std::vector<std::size_t>{6}));
    CHECK_EQ(p5.total_tokens, std::size_t{10});
    CHECK(p5.over_budget);
    
}

TEST(ctx_protected_survive) {
    std::vector<ContextItem> items{
        {Role::System, 100, false},    // 0
        {Role::User, 10, false},       // 1
        {Role::Assistant, 10, true},   // 2  
        {Role::Tool, 10, false},       // 3  
        {Role::User, 10, false},       // 4 recent: protected 
    };
    ContextPlan p = select_context(items, 0, 1);
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 2, 4}));
    CHECK_EQ(p.total_tokens, std::size_t{120});
    CHECK(p.over_budget);

}

TEST(ctx_edge_cases) {
    std::vector<ContextItem> items{
        {Role::System, 100, false},    // 0  recent: protected 
        {Role::User, 10, false},       // 1  recent: protected 
        {Role::Assistant, 10, true},   // 2  recent: protected 
    };
    ContextPlan p = select_context(items, 3, 10);
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0,1,2}));
    CHECK_EQ(p.total_tokens, std::size_t{120});
    CHECK(p.over_budget);

    std::vector<ContextItem> empty_items{};
    ContextPlan p2 = select_context(empty_items, 3, 10);
    CHECK_EQ(p2.keep, (std::vector<std::size_t>{}));
    CHECK_EQ(p2.total_tokens, std::size_t{0});
    CHECK(!p2.over_budget);
    
}

//========================================
// MORE CONTEXT TESTS
//========================================

TEST(pol_allowlist) {
    AllowlistPolicy allowlist({"ls", "cat"});
    CommandRequest req;
    req.program = "ls";
    req.args = {"-l"};
    Decision d = allowlist.evaluate(req);
    CHECK(d.kind == Decision::Kind::Allow);
    CHECK_EQ(d.policy, std::string("allowlist"));
    CHECK(!d.reason.empty());

    req.program = "rm";
    req.args = {"-rf", "/"};
    d = allowlist.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("allowlist"));
    CHECK(!d.reason.empty());
    
    req.program = "lsx";
    req.args = {};
    d = allowlist.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("allowlist"));
    CHECK(!d.reason.empty());
}

TEST(pol_patterns) {
    ArgumentPatternPolicy app({";", "rm -rf", "sudo"});
    CommandRequest req;
    req.program = "cat";
    req.args = {"a;" , "rm", "b"};
    Decision d = app.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("patterns"));
    CHECK(!d.reason.empty());

    req.program = "rm";
    req.args = {"-rf", "/"};
    d = app.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("patterns"));
    CHECK(!d.reason.empty());
    
    req.program = "sudo";
    req.args = {"ls"};
    d = app.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("patterns"));
    CHECK(!d.reason.empty());

    req.program = "ls";
    req.args = {"-l"};
    d = app.evaluate(req);
    CHECK(d.kind == Decision::Kind::Allow);
    CHECK_EQ(d.policy, std::string("patterns"));
    CHECK(!d.reason.empty());

    ArgumentPatternPolicy app2({"", ";"});
    req.program = "ls";
    req.args = {"-l"};
    d = app2.evaluate(req);
    CHECK(d.kind == Decision::Kind::Allow);
    CHECK_EQ(d.policy, std::string("patterns"));
    CHECK(!d.reason.empty());
}

TEST(pol_confirm) {
    ConfirmPolicy cp({"git", "make"});
    CommandRequest req;
    req.program = "git";
    req.args = {"status"};
    Decision d = cp.evaluate(req);
    CHECK(d.kind == Decision::Kind::Ask);
    CHECK_EQ(d.policy, std::string("confirm"));
    CHECK(!d.reason.empty());

    req.program = "ls";
    req.args = {};
    d = cp.evaluate(req);
    CHECK(d.kind == Decision::Kind::Allow);
    CHECK_EQ(d.policy, std::string("confirm"));
    CHECK(!d.reason.empty());
}

TEST(pol_rate_limit_sliding) {
    ManualClock clock(0);
    RateLimitPolicy p(2, 10.0, clock);   // at most 2 per 10 s
    CommandRequest req;
    req.program = "ls";
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 0
    CHECK(p.tracked() == 1u);
    clock.advance(3);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 3
    CHECK(p.tracked() == 2u);
    clock.advance(2);
    CHECK(p.evaluate(req).kind == Decision::Kind::Deny);    // t = 5
    CHECK(p.tracked() == 2u);
    clock.advance(5);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 10
    CHECK(p.tracked() == 2u);
    clock.advance(2);
    CHECK(p.evaluate(req).kind == Decision::Kind::Deny);   // t = 12
    CHECK(p.tracked() == 2u);
    clock.advance(1);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 13
    CHECK(p.tracked() == 2u);

    RateLimitPolicy p2(0, 10.0, clock);
    CHECK(p2.evaluate(req).kind == Decision::Kind::Deny);   // t = 0
    CHECK(p2.tracked() == 0u);
}

TEST(pol_chain_basics) {
    PolicyChain chain;
    CommandRequest req;
    req.program = "git";
    Decision d = chain.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("chain"));

    PolicyChain chain2;
    CHECK(!chain2.add(nullptr));
    CHECK_EQ(chain2.size(), 0u);

    PolicyChain chain3;
    auto allow = std::make_unique<FixedPolicy>(Decision::Kind::Allow, "ok");
    auto allow2 = std::make_unique<FixedPolicy>(Decision::Kind::Allow, "ok");
    REQUIRE(chain3.add(std::move(allow)));
    REQUIRE(chain3.add(std::move(allow2)));
    d = chain3.evaluate(req);
    CHECK(d.kind == Decision::Kind::Allow);
    CHECK_EQ(d.policy, std::string("chain"));
}

TEST(pol_chain_precedence) {
    auto ask1 = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask1");
    auto ask2 = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask2");
    PolicyChain chain;
    REQUIRE(chain.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "ok")));
    REQUIRE(chain.add(std::move(ask1)));
    REQUIRE(chain.add(std::move(ask2)));
    CommandRequest req;
    req.program = "git";
    Decision d = chain.evaluate(req);
    CHECK(d.kind == Decision::Kind::Ask);
    CHECK_EQ(d.policy, std::string("ask1"));

    PolicyChain chain2;
    auto deny = std::make_unique<FixedPolicy>(Decision::Kind::Deny, "no");
    auto after = std::make_unique<FixedPolicy>(Decision::Kind::Allow, "after");
    FixedPolicy* after_ptr = after.get();   // still valid: the chain owns it now
    REQUIRE(chain2.add(std::move(deny)));
    REQUIRE(chain2.add(std::move(after)));
    d = chain2.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("no"));
    CHECK_EQ(after_ptr->calls, 0);     // never evaluated: the chain stopped at the Deny

    PolicyChain chain3;
    auto ask = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask");
    auto deny2 = std::make_unique<FixedPolicy>(Decision::Kind::Deny, "no");
    REQUIRE(chain3.add(std::move(ask)));
    REQUIRE(chain3.add(std::move(deny2)));
    d = chain3.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("no"));

    PolicyChain chain4;
    auto allow = std::make_unique<FixedPolicy>(Decision::Kind::Allow, "ok");
    auto deny3 = std::make_unique<FixedPolicy>(Decision::Kind::Deny, "no");
    auto allow2 = std::make_unique<FixedPolicy>(Decision::Kind::Allow, "ok");
    FixedPolicy* allow2_ptr = allow2.get();
    REQUIRE(chain4.add(std::move(allow)));
    REQUIRE(chain4.add(std::move(deny3)));
    REQUIRE(chain4.add(std::move(allow2)));
    d = chain4.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("no"));
    CHECK_EQ(allow2_ptr->calls, 0);
}

TEST(pol_chain_nested) {
    PolicyChain outer;
    auto inner = std::make_unique<PolicyChain>();
    inner->add(std::make_unique<AllowlistPolicy>(std::vector<std::string>{"ls"}));
    CommandRequest req;
    REQUIRE(outer.add(std::move(inner)));
    req.program = "rm";
    req.args = {};
    Decision d = outer.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("allowlist"));
    CHECK(!d.reason.empty());

    req.program = "ls";
    req.args = {};
    d = outer.evaluate(req);
    CHECK(d.kind == Decision::Kind::Allow);
    CHECK_EQ(d.policy, std::string("chain"));
    CHECK(!d.reason.empty());
    
}

//========================================
// MORE GRAPH TESTS
//========================================

TEST(graph_order_success) {
    DepGraph g;
    g = make_graph({"a", "b", "c", "d"}, {
        {"a", "b"},
        {"b", "c"},
    });
    std::vector<std::string> order;
    std::string error;
    REQUIRE(g.order_from("a", &order, &error));
    CHECK_EQ(order, (std::vector<std::string>{"c", "b", "a"}));

    DepGraph g1;
    g1 = make_graph({"a", "b", "c", "d"}, {
        {"a", "b"},
        {"a", "c"},
        {"b", "d"},
        {"c", "d"}
    });
    std::vector<std::string> order1;
    std::string error1;
    REQUIRE(g1.order_from("a", &order1, &error1));
    CHECK_EQ(order1, (std::vector<std::string>{"d", "b", "c", "a"}));

    DepGraph g2;
    g2 = make_graph({"a", "b", "c", "d"}, {});
    std::vector<std::string> order2;
    std::string error2;
    REQUIRE(g2.order_from("a", &order2, &error2));
    CHECK_EQ(order2, (std::vector<std::string>{"a"}));

}

TEST(graph_errors_exact) {
    DepGraph g;
    g = make_graph({"a"}, {
        {"a", "a"}
    });
    std::vector<std::string> order;
    std::string error;
    CHECK(!g.order_from("a", &order, &error));
    CHECK_EQ(error, std::string("cycle: a -> a"));

    DepGraph g1;
    g1 = make_graph({"a", "b", "c"}, {
        {"a", "b"},
        {"b", "c"},
        {"c", "a"}
    });
    std::vector<std::string> order1;
    std::string error1;
    CHECK(!g1.order_from("a", &order1, &error1));
    CHECK_EQ(error1, std::string("cycle: a -> b -> c -> a"));

    DepGraph g2;
    g2 = make_graph({"a", "b", "c"}, {
        {"a", "b"},
        {"b", "c"},
        {"c", "b"}
    });
    std::vector<std::string> order2;
    std::string error2;
    CHECK(!g2.order_from("a", &order2, &error2));
    CHECK_EQ(error2, std::string("cycle: b -> c -> b"));

    DepGraph g3;
    g3 = make_graph({"a", "b", "c"}, {
        {"a", "b"},
        {"a", "c"},
        {"c", "a"}
    });
    std::vector<std::string> order3;
    std::string error3;
    CHECK(!g3.order_from("a", &order3, &error3));
    CHECK_EQ(error3, std::string("cycle: a -> c -> a"));

    CHECK(!g3.order_from("zzz", &order3, &error3));
    CHECK_EQ(error3, std::string("unknown: zzz"));

    DepGraph g4;
    g4 = make_graph({"a", "b"}, {
        {"a", "b"},
        {"b", "gone"},
    });
    std::vector<std::string> order4;
    std::string error4;
    CHECK(!g4.order_from("a", &order4, &error4));
    CHECK_EQ(error4, std::string("missing: gone (required by b)"));
}

TEST(graph_dependents_order) {
    DepGraph g;
    g = make_graph({"a", "b", "c", "d"}, {
        {"a", "b"},
        {"a", "c"},
        {"b", "d"},
        {"c", "d"}
    });
    CHECK_EQ(g.dependents("d"), (std::vector<std::string>{"b", "c", "a"}));

    DepGraph g1;
    g1 = make_graph({"a", "b"}, {
        {"a", "b"},
        {"b", "a"}
    });
    CHECK_EQ(g1.dependents("a"), (std::vector<std::string>{"b"}));

    DepGraph g2;
    g2 = make_graph({"a", "b"}, {
        {"a", "b"},
        {"b", "gone"}
    });
    CHECK_EQ(g2.dependents("gone"), (std::vector<std::string>{"b", "a"}));
    CHECK(g2.dependents("nothing").empty());
}

//========================================
// MORE INDEX TESTS
//========================================

TEST(index_postings_once) {
    SkillIndex ix;
    ix.add(0, "table table format");
    REQUIRE(ix.postings("table") != nullptr);
    CHECK_EQ(*ix.postings("table"), (std::vector<std::size_t>{0}));
    CHECK(ix.postings("nope") == nullptr);
    CHECK_EQ(ix.word_count(), std::size_t{2});
}

TEST(index_empty_cases) {
    SkillIndex ix;
    ix.add(0, "format numbers");
    ix.add(1, "csv report with table and numbers");
    ix.add(2, "table format");
    ix.add(3, "unrelated");
    CHECK_EQ(ix.search("", 10), (std::vector<std::size_t>{}));
    CHECK_EQ(ix.search("format table", 0), (std::vector<std::size_t>{}));
   CHECK(ix.search("zebra giraffe", 10).empty());
}

TEST(index_timing_vs_linear) {
    std::mt19937 rng(42);
    std::uniform_int_distribution<int> word(0, 499);
    auto random_word = [&]() { return "w" + std::to_string(word(rng)); };

    // 100 two-word queries, each one is made once and then reused for every size
    std::vector<std::string> queries;
    for (int q = 0; q < 100; ++q) queries.push_back(random_word() + " " + random_word());

    for (std::size_t n : {std::size_t{100}, std::size_t{1000}, std::size_t{5000}}) {
        // build n documents of 10 words each, and index them
        std::vector<std::string> docs;
        SkillIndex ix;
        for (std::size_t d = 0; d < n; ++d) {
            std::string text;
            for (int w = 0; w < 10; ++w) text += random_word() + " ";
            docs.push_back(text);
            ix.add(d, text);
        }

        // time the index searches on the same queries
        std::vector<std::vector<std::size_t>> fast;
        auto t0 = std::chrono::steady_clock::now();
        for (const auto& q : queries) fast.push_back(ix.search(q, 5));
        auto t1 = std::chrono::steady_clock::now();

        // time the linear scan on the same queries
        std::vector<std::vector<std::size_t>> slow;
        auto t2 = std::chrono::steady_clock::now();
        for (const auto& q : queries) slow.push_back(linear_search(docs, q, 5));   //
        auto t3 = std::chrono::steady_clock::now();

        double index_ms  = std::chrono::duration<double, std::milli>(t1 - t0).count() / queries.size();
        double linear_ms = std::chrono::duration<double, std::milli>(t3 - t2).count() / queries.size();
        std::cout << n << " docs: index " << index_ms << " ms/query, linear "
                  << linear_ms << " ms/query, speedup " << linear_ms / index_ms << "x\n";

        CHECK_EQ(fast, slow);   // both must rank identically
    }
}

int main(int argc, char** argv) { return mt::run_all(argc, argv); }
