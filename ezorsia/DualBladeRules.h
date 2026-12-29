#pragma once

namespace DualBlade {
constexpr bool Job(int id) { return id >= 430 && id <= 434; }
constexpr bool Skill(int id) { return Job(id / 10000); }
// Reset tabs exclude the novice page. The six job pages still spend
// points from just four scroll groups, indexed from zero in both dialogs.
constexpr int ResetJob(int tab) {
    return tab == 0 ? 400 : tab > 0 && tab < 6 ? 429 + tab : -1;
}
constexpr int ResetPage(int job) {
    return job == 400 ? 0 : Job(job) ? job - 429 : -1;
}
constexpr int ResetGroup(int tab) {
    return tab < 0 || tab >= 6 ? -1 : tab < 4 ? tab / 2 : tab - 2;
}
constexpr int BudgetStage(int job) { return ResetGroup(ResetPage(job)) + 1; }
constexpr bool ResetAllowed(int page, int unlocked, int group, bool target) {
    const int budget = ResetGroup(page);
    return budget >= 0 && page < unlocked && group >= 0 && group < 4 &&
        (target ? budget == group : budget <= group);
}
}
