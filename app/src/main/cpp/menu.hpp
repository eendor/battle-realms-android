#pragma once
// Native title and Skirmish setup screens, drawn with the installed Interface.H2O menu art.
#include "chrome.hpp"
#include "platform.hpp"
#include "scene.hpp"
#include <map>
#include <memory>

namespace br {
struct MenuChoice {
    std::string map{"[ZE] Crescent Island.bre"}, profile{"shinja"};
    int clan{0}, enemy{3}, hud{100};
    bool left{}, twist{};
};

class Menu {
public:
    Menu(SDL_Window* window,Platform& os);
    ~Menu();
    // Shows the title (or the setup screen directly) until the player starts a battle (true) or quits (false).
    bool run(MenuChoice& choice,bool atSetup);
    // One frame of the loading card, shown while the match builds.
    void loading(const std::string& map,const std::string& detail);
private:
    enum class Screen { Title, Setup };
    struct Hit { std::string id; float x,y,w,h; bool contains(float px,float py) const { return px>=x && px<=x+w && py>=y && py<=y+h; } };
    SDL_Window* window_;
    Platform& os_;
    int w_{}, h_{};
    float density_{1};
    std::array<int,4> insets_{};
    std::unique_ptr<Canvas> canvas_;
    std::unique_ptr<Skin> skin_;
    Chrome chrome_;
    std::array<Sprite,4> crests_;
    std::unique_ptr<Archive> levels_;
    std::vector<std::string> maps_, profiles_;
    std::map<std::string,Sprite> previews_;
    std::map<std::string,int> players_;
    Screen screen_{Screen::Title};
    std::vector<Hit> hits_;
    std::string pressed_, signature_;
    float scroll_{}, clock_{};
    bool dragging_{};
    float dragStart_{}, scrollStart_{};
    float u() const { return 48.f*density_; }
    Sprite preview(const std::string& map);
    void drawTitle();
    void drawSetup(const MenuChoice& c);
    bool tap(const std::string& id,MenuChoice& c,bool& start,bool& quit);
    void logLayout();
};
std::string mapTitle(std::string file);
}
