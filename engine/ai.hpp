#pragma once
#include "sim.hpp"

namespace br::sim {
// AIProfiles/*.ini [AIPlayerSettings]; every weight is 0..100.
struct Profile {
    std::string name{"Default"};
    int aggressiveness{50}, cleverness{50}, exploration{0}, harassment{0}, intelligence{50};
    int attention{50}, gearUsage{50}, memory{50}, horses{50}, heroes{50}, healers{50};
};
Profile parseProfile(std::string_view ini);

enum class Difficulty : uint8_t { Easy = 0, Normal = 1, Hard = 2 };

class Brain {
public:
    Brain(int player,Profile profile,Difficulty difficulty=Difficulty::Normal)
        : player_(player), p_(std::move(profile)), difficulty_(difficulty) {}
    void update(World& w);
    const Profile& profile() const { return p_; }
    Difficulty difficulty() const { return difficulty_; }
    int waves() const { return waves_; }
private:
    int player_;
    Profile p_;
    Difficulty difficulty_{Difficulty::Normal};
    uint64_t next_{};
    int waves_{};
    bool attacking_{};
    std::set<size_t> visitedGoals_;
    void economy(World& w);
    void construct(World& w);
    void train(World& w);
    void tactics(World& w);
    void gear(World& w);
    void army(World& w);
    std::optional<Vec2> site(World& w,int type) const;
};
}
