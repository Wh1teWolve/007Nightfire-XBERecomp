#pragma once

struct X86Context;

namespace game {

struct Overview {
    float at[3] = {};
    float to[3] = {};
    float angle = 60;  // vertical, degrees
};

// the people's views from above the map while the views draw, and its own again (nullptr)
void SetOverview(const Overview* camera);
bool OverviewOn();
void OverviewBeforeViews(X86Context& ctx);
void OverviewAfterViews();

}  // namespace game
