// src/memory/context_builder.cpp — YOU IMPLEMENT. Spec §4.4.

#include "memory/context_builder.h"
#include "util/min_heap.h"

ContextPlan select_context(const std::vector<ContextItem>& items,
                           std::size_t budget, std::size_t keep_recent) {
    // TODO: total the tokens; if they fit, keep everything. Otherwise push
    // every unprotected item onto a MinHeap keyed on (drop_rank(role), index)
    // and pop/drop until the total fits or the heap is empty.
    //
    // Clues:
    //  * Heap entries:  MinHeap<std::pair<int, std::size_t>> heap;
    //    std::pair compares .first, then .second, which is exactly
    //    "lowest rank first, then oldest first".
    //  * "The last keep_recent items" start at index items.size() - keep_recent,
    //    but these are unsigned: if keep_recent > items.size() that
    //    subtraction wraps around to a huge number. Handle that case first.
    //  * A vector<bool> keep(items.size(), true) makes the final pass easy:
    //    collect the indices still marked true, in ascending order.
    //  * total_tokens is the sum of the KEPT items; over_budget is
    //    total_tokens > budget.
    
    std::vector<bool> protect(items.size(), false);
    std::vector<bool> keep(items.size(), true);
    std::vector<size_t> kept_items;
    std::size_t item_number = 0;
    std::size_t token_count = 0;
    std::size_t start;                       
    if(keep_recent >= items.size()) start = 0;
    else start = items.size()-keep_recent;

    for(const auto& item : items) {
        
        if(item.pinned) protect[item_number] = true;
        else if(item_number >= start) protect[item_number] = true;
        else if(item.role == Role::System) protect[item_number] = true;

        token_count += item.tokens;
        ++item_number;
    }

    

    MinHeap<std::pair<int,std::size_t>> heap;

    for(std::size_t i = 0; i < items.size(); i++) {
        if(!protect[i]) heap.push({drop_rank(items[i].role), i});
    }

    while(token_count > budget && !heap.empty()) {
        std::pair<int,std::size_t> lowest_ranker = heap.pop();
        keep[lowest_ranker.second] = false;
        token_count -= items[lowest_ranker.second].tokens;
    }

    for(std::size_t i = 0; i < items.size(); i++) {
        if(keep[i]) kept_items.push_back(i);
    }

    bool over_budget = token_count > budget;

    ContextPlan plan{kept_items, token_count, over_budget};
    return plan;
    

}
