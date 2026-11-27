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

class Brain {
public:
    Brain(int player,Profile profile) : player_(player), p_(std::move(profile)) {}
    void update(World& w);
    const Profile& profile() const { return p_; }
    int waves() const { return waves_; }
private:
    int player_;
    Profile p_;
    uint64_t next_{};
    int waves_{};
    bool attacking_{};
    void economy(World& w);
    void construct(World& w);
    void train(World& w);
    void gear(World& w);
    void army(World& w);
    std::optional<Vec2> site(World& w,int type) const;
};
}
