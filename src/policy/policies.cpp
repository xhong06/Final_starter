// src/policy/policies.cpp — YOU IMPLEMENT. Spec §5.2.

#include "policy/policies.h"

#include <utility>


AllowlistPolicy::AllowlistPolicy(const std::vector<std::string>& programs) : programs_(programs.begin(), programs.end()) {}

Decision AllowlistPolicy::evaluate(const CommandRequest& req) {
    // TODO
    // Clue: test membership with  programs_.count(x) > 0  or
    // programs_.find(x) != programs_.end().  (contains() is C++20; this
    // project is C++17.)  Build results with Decision::allow(reason, name())
    // and Decision::deny(reason, name()). Any non-empty reason is fine;
    // naming the program ("'rm' is not on the allowlist") helps the user.
    
    if(programs_.find(req.program) != programs_.end()){
       return Decision::allow(req.program + "is allowed", name());
    } else {
        return Decision::deny( req.program + "not implemented", name());
    }

    
}

ArgumentPatternPolicy::ArgumentPatternPolicy(std::vector<std::string> patterns)
    : patterns_(std::move(patterns)) {}

Decision ArgumentPatternPolicy::evaluate(const CommandRequest& req) {
    // TODO: search req.command_line() for each pattern.
    // Clue: std::string::find returns std::string::npos when it finds
    // nothing, NOT 0 or false. "if (line.find(p))" is true for almost
    // everything. Compare with npos.
    // Clue: skip empty patterns: every string "contains" the empty string.
    
    std::string parsed = req.command_line();

    for(const std::string& pattern : patterns_) {
        if(pattern.empty()) {
            continue;
        } 
        if(parsed.find(pattern) != std::string::npos) {
            return Decision::deny("command contains forbidden pattern \"" + pattern + "\"", name());
        }
    }
    
    return Decision::allow("no patterns detected", name());
}

ConfirmPolicy::ConfirmPolicy(const std::vector<std::string>& programs) : programs_(programs.begin(), programs.end()){}

Decision ConfirmPolicy::evaluate(const CommandRequest& req) {
    // TODO: Decision::ask(...) for listed programs, Decision::allow(...) otherwise.
    if(programs_.find(req.program) != programs_.end()) return Decision::ask("'" + req.program + "' requires confirmation", name());
    else return Decision::allow("'" + req.program + "' needs no confirmation", name());
}

RateLimitPolicy::RateLimitPolicy(std::size_t max_commands, double window_seconds, const Clock& clock)
    : max_(max_commands), window_(window_seconds), clock_(clock) {}

Decision RateLimitPolicy::evaluate(const CommandRequest& req) {
    // TODO: drop timestamps that left the window, then decide.
    // Clues, in order:
    //  1. now = clock_.now_seconds().
    //  2. While the queue is NOT empty and its front timestamp has left the
    //     window, pop it. A timestamp s is still INSIDE when now - s < window_,
    //     so it has left when now - s >= window_ (exactly window_ seconds old
    //     counts as gone). Calling front() on an empty queue is undefined
    //     behavior (UBSan says "misaligned address"): check empty() first.
    //  3. If the queue already holds max_ timestamps: Deny, and do NOT push.
    //  4. Otherwise push(now) and Allow. Only allowed requests are recorded.
    double t = clock_.now_seconds();
    while(!times_.empty() && t-times_.front() >= window_) {
        times_.pop();
    }
    if(times_.size() >= max_) return Decision::deny("rate limit: " + std::to_string(max_) + " commands per " + std::to_string(window_) + " s", name());
    else {
        times_.push(t);
        return Decision::allow("Command " + req.program + " run", name());
    }

}

std::size_t RateLimitPolicy::tracked() const noexcept { return times_.size(); }
