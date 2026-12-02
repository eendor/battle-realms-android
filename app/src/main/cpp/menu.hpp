#pragma once
// Native Title, Campaign Stories, 2-8 Player Skirmish Setup, LAN Multiplayer Lobby, and Options screens,
// drawn with the installed Interface.H2O menu art.
#include "campaign.hpp"
#include "chrome.hpp"
#include "net.hpp"
#include "platform.hpp"
#include "scene.hpp"
#include <algorithm>
#include <map>
#include <memory>

namespace br {
struct MenuChoice {
    enum class Mode : uint8_t { Skirmish, Campaign, Lan } mode{Mode::Skirmish};
    std::string map{"[ZE] Crescent Island.bre"}, profile{"shinja"};
    int clan{0}, enemy{3}, hud{100}, town{1}, army{2}, speed{1}, difficulty{1};
    bool left{}, twist{}, invertPan{}, fogOfWar{true};
    // Full 2-8 player skirmish / LAN configuration
    std::vector<sim::PlayerSlot> slots;
    int localPlayer{0};
    // Campaign mission selection
    std::string missionId{"tut_1"};
    std::optional<MissionScript> missionScript;
    bool resumeMission{};
    std::shared_ptr<const std::vector<MissionScript>> missions;
    std::optional<MissionSave> skirmishResume;
    // Active LAN multiplayer session (non-null when launching a LAN game)
    std::shared_ptr<net::LanSession> lan;
};

class Menu {
public:
    Menu(SDL_Window* window,Platform& os);
    ~Menu();
    // Shows the menus until the player starts a battle (true) or quits (false).
    bool run(MenuChoice& choice,bool atSetup);
    bool startCampaign(MenuChoice& choice,const std::string& id,bool resume=false);
    void reportMissionError(std::string message) { missionStatus_=std::move(message); }
    // One frame of the loading card with Battle Realms' authentic progress bar.
    void loading(const std::string& map,const std::string& detail,float progress=0.5f);
private:
    enum class Screen { Title, Setup, Campaign, Lan, LanLobby, Options };
    struct Hit { std::string id; float x,y,w,h; bool contains(float px,float py) const { return px>=x && px<=x+w && py>=y && py<=y+h; } };
    SDL_Window* window_;
    Platform& os_;
    int w_{}, h_{};
    float density_{1};
    std::array<int,4> insets_{};
    std::unique_ptr<Canvas> canvas_;
    std::unique_ptr<Skin> skin_;
    Chrome chrome_;
    std::array<float,3> emblemBounds_{};
    std::array<Sprite,4> crests_;
    std::unique_ptr<Archive> levels_, singleLevels_;
    std::vector<std::string> maps_, profiles_;
    std::map<std::string,Sprite> previews_;
    std::map<std::string,int> players_;
    Screen screen_{Screen::Title};
    std::vector<Hit> hits_;
    std::string pressed_, signature_;
    float scroll_{}, clock_{}, lastBroadcast_{};
    bool dragging_{};
    float dragStart_{}, scrollStart_{};
    // Skirmish 2-8P slot editor & LAN state
    int playerCount_{2};
    std::vector<sim::PlayerSlot> skirmishSlots_;
    net::LanDiscovery discovery_;
    std::shared_ptr<net::LanSession> lan_;
    std::string directIp_{"192.168.1."};
    std::string lanStatus_;
    std::shared_ptr<std::vector<MissionScript>> missions_=std::make_shared<std::vector<MissionScript>>();
    std::set<std::string> completedMissions_, savedMissions_;
    std::string missionStatus_;
    bool unlocked(const MissionScript& s) const { return s.unlockAfter.empty() || completedMissions_.contains(s.unlockAfter); }
    const MissionScript* chosenMission(const std::string& id) const;
    std::span<const MissionScript> shelf(const std::string& section) const;

    float u() const { return std::max(24.f*density_,std::min(42.f*density_,float(h_)*0.085f)); }
    float edge(float fraction) const { return std::clamp(float(h_)*fraction,7.f,18.f); }
    float safeL() const { return insets_[0]+edge(.013f); }
    float safeT() const { return insets_[1]+edge(.011f); }
    float safeR() const { return float(w_-insets_[2])-edge(.013f); }
    float safeB() const { return float(h_-insets_[3])-edge(.015f); }
    Sprite preview(const std::string& map,bool singlePlayer=false);
    void ensureSlots(const MenuChoice& c);
    void loadGraphics();
    void drawTitle();
    void drawSetup(const MenuChoice& c);
    void drawCampaign(const MenuChoice& c);
    void drawLan(const MenuChoice& c);
    void drawLanLobby(const MenuChoice& c);
    void drawOptions(const MenuChoice& c);
    bool tap(const std::string& id,MenuChoice& c,bool& start,bool& quit);
    void logLayout(int hud);
};
std::string mapTitle(std::string file);
}
