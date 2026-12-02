// Host integration check for 8-player teams, horses/stables, watchtowers, hero/clan gear,
// campaign stories (Levels_Single.H2O + LTE), and LAN lockstep networking.
#include "ai.hpp"
#include "campaign.hpp"
#include "net.hpp"
#include "camera.hpp"
#include "visual_fx.hpp"
#include "event_feedback.hpp"
#include "audio_mix.hpp"
#include "audio_stream.hpp"
#include "sound.hpp"
#include "interface.hpp"
#include "mobile.hpp"
#include "menu_motion.hpp"
#include "skirmish_save.hpp"
#include <limits>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <thread>

using namespace br;
using namespace br::sim;

int main(int argc, char** argv) {
    if (argc < 2) { std::cerr << "usage: check_features <game-dir>\n"; return 1; }
    std::filesystem::path root = argv[1];
    auto open = [&](const std::string& rel) -> File {
        auto p = root / rel;
        FILE* f = std::fopen(p.string().c_str(), "rb");
        require(f != nullptr, "Cannot open " + p.string());
        return File(f, std::fclose);
    };

    Rules rules(open("Battle Realms.xlsx"));
    {
        auto path=std::filesystem::path(__FILE__).parent_path().parent_path()/"app/src/main/assets/missions/chapters.mission";
        auto chapters=parseMissionScripts(readMissionFile(path.string()));
        require(chapters.size()==35,"35 playable story definitions required");
        resolveChapterText(chapters,rules,open);
        Archive single(open("Levels/Levels_Single.H2O"));
        auto cat=Catalog::build(rules);
        auto invalidData=readMissionFile(path.string());
        const auto unlock=invalidData.find("unlock tut_1");
        require(unlock!=std::string::npos,"Missing tutorial unlock fixture");
        invalidData.replace(unlock,std::string("unlock tut_1").size(),"unlock missing_mission");
        bool rejected=false;
        try { parseMissionScripts(invalidData); }
        catch (const std::runtime_error& e) { rejected=std::string_view(e.what()).find("missing_mission")!=std::string_view::npos; }
        require(rejected,"Missing campaign dependency was accepted");
        for (const auto& chapter:chapters) {
            auto map=parseMap(single.read(chapter.mapFile));
            for (const auto& zone:chapter.zones) if (!zone.landmark.empty()) {
                auto waypoint=std::find_if(map.waypoints.begin(),map.waypoints.end(),[&](const auto& entry) {
                    return canonical(entry.name)==canonical(zone.landmark);
                });
                if (waypoint!=map.waypoints.end()) {
                    require(map.tryFloor(waypoint->position.x,waypoint->position.y).has_value(),
                            chapter.id+": waypoint outside terrain: "+zone.landmark);
                } else {
                    auto cast=std::find_if(map.cast.begin(),map.cast.end(),[&](const auto& entry) {
                        return canonical(entry.label)==canonical(zone.landmark);
                    });
                    require(cast!=map.cast.end() && map.tryFloor(cast->position.x,cast->position.y).has_value(),
                            chapter.id+": unresolved or out-of-bounds site: "+zone.landmark);
                }
            }
            for (const auto& trigger:chapter.triggers) for (const auto& action:trigger.actions)
                if (action.kind==MissionActionKind::Dialogue && !action.key.empty() && action.key!="goal" && !action.subtitleOnly) {
                    require(!action.archive.empty() && !action.member.empty(),
                            chapter.id+": missing voice: "+action.key+" "+std::to_string(action.amount));
                    Archive(open(action.archive)).member(action.member);
                }
            MatchSetup setup; setup.scripted=true; setup.spawnWildlife=false; setup.seed=chapter.seed;
            setup.slots={{chapter.playerClan,false,0},{chapter.enemyClan,false,1},{chapter.playerClan,false,0}};
            World w(cat,map,setup); MissionRuntime r(chapter,w);
            require(r.group("hero").size()==1 && w.get(r.group("hero").front())->owner==0,"Missing playable story hero: "+chapter.id);
            require(!w.over() && r.objectives().size()>=2,"No playable stages: "+chapter.id);
            w.step(); r.update(w); w.events.clear();
            MissionSave s{chapter.id,r.save(),chapter.fingerprint,w.tick(),w.stateHash(),{}};
            World restored(cat,map,setup); MissionRuntime resumed(chapter,restored);
            replayMission(decodeMissionSave(encodeMissionSave(s)),restored,resumed);
            if (chapter.id=="tut_1") {
                const auto sites=resumed.activeObjectiveSites();
                const auto village=resumed.zoneCenter("village");
                require(sites.size()==1 && sites.front().x==village.x && sites.front().y==village.y,
                        "Active tutorial destination did not produce a minimap marker");
                require(!nextMission(chapters,chapter,{},{}),"Unfinished mission can advance");
                const auto* successor=nextMission(chapters,chapter,{chapter.id},{});
                require(successor && successor->id=="tut_2","Victory did not advance to the next tutorial");
                resumed.issue({Command::Move,0,resumed.group("hero"),resumed.zoneCenter("village")},restored);
                for (int i=0;i<2400 && !resumed.counter("stage");++i) {
                    restored.step(); resumed.update(restored); restored.events.clear();
                }
                require(resumed.objectives()[0].state==ObjectiveState::Complete && resumed.objectives()[1].state==ObjectiveState::Active &&
                        resumed.group("sperri").size()==1 && restored.get(resumed.group("sperri").front())->type==5,
                        "Reaching the tutorial clearing did not recruit Sperri and advance the objective");
                require(resumed.activeObjectiveSites().empty(),"Completed objective marker remained visible");
            }
            if (chapter.id=="dragon_1a") for (bool dragon:{false,true}) {
                World choice(cat,map,setup); MissionRuntime branch(chapter,choice);
                int horse=-1; for (int id:branch.group("bandits")) if (choice.get(id)->type==cat.horseTrainedType) horse=id;
                require(horse>=0,"Missing Chapter 1A horse");
                branch.issue({Command::Attack,0,branch.group("hero"),{},horse},choice);
                require(!branch.counter("alignment"),"Attacking a horse selected Kenji's allegiance");
                int target=branch.alignmentTarget(dragon,choice);
                Command attack{Command::Attack,0,branch.group("hero"),{},target};
                branch.issue(attack,choice); choice.step(); branch.update(choice);
                require(choice.get(target)->owner==1 && branch.objectives()[0].state==ObjectiveState::Complete &&
                        branch.objectives()[1].state==ObjectiveState::Active,"Alignment did not start the correct battle");
                MissionSave saved{chapter.id,branch.save(),chapter.fingerprint,choice.tick(),choice.stateHash(),{{0,attack}}};
                World next(cat,map,setup); MissionRuntime loaded(chapter,next);
                replayMission(decodeMissionSave(encodeMissionSave(saved)),next,loaded);
                for (int id:loaded.group("foes")) next.destroy(id);
                next.step(); loaded.update(next);
                require(next.isWinner(0),"Branch battle did not resolve to victory");
                const auto proof=std::filesystem::current_path()/"generated"/(dragon?"dragon-choice.txt":"serpent-choice.txt");
                completeMission(proof.string(),chapter.id,loaded.alignmentUnlock());
                auto progress=readMissionProgress(proof.string());
                const auto* nextChapter=nextMission(chapters,chapter,progress,loaded.alignmentUnlock());
                require(nextChapter && nextChapter->id==(dragon?"dragon_2b":"serpent_2b"),
                        "Next Chapter did not follow the alignment choice");
                const auto other=dragon?"dragon_1a_serpent":"dragon_1a_dragon";
                progress.insert(other);
                require(nextMission(chapters,chapter,progress,loaded.alignmentUnlock())==nextChapter,
                        "Earlier alignment completion overrode the current choice");
                progress.erase(other);
                for (const auto& successor:chapters) if (successor.id=="dragon_2b" || successor.id=="serpent_2b")
                    require(progress.contains(successor.unlockAfter)==(dragon==(successor.id=="dragon_2b")),"Wrong alignment unlock");
            }
            w.destroy(r.group("hero").front()); w.step(); r.update(w);
            require(w.over() && !w.isWinner(0),"Lost story party leader did not resolve defeat: "+chapter.id);
        }
        std::cout<<"chapter_runtime_ok chapters="<<chapters.size()<<" alignment_branches=2 tutorial_recruit=1\n";
    }
    {
        // These are the Issen start coordinates in the shipped Tutorial 1 SAM,
        // not the multiplayer start nearest the middle of the map.
        Archive single(open("Levels/Levels_Single.H2O"));
        auto map=parseMap(single.read("Tutorial 1.sam"));
        auto kenji=std::find_if(map.waypoints.begin(),map.waypoints.end(),[](const auto& p){return p.name=="WP_KENJI1";});
        int failures=0;
        auto check=[&](bool ok,const char* message){if (!ok) {++failures; std::cerr<<message<<'\n';}};
        check(kenji!=map.waypoints.end() && std::abs(kenji->position.x-20.14f)<.02f &&
              std::abs(kenji->position.y-15.98f)<.02f,"Tutorial start is not the authored Kenji waypoint");
        EffectLibrary effects(open);
        auto layers=effects.effect("Arrow_Flying.lfx");
        check(!layers.empty() && layers.front()->image && !layers.front()->frames.empty(),
              "Installed model-archive flight effect has no drawable frame");
        auto scenario=rules;
        int archer=rules.unitCode("UNIT_D_ARCHER");
        scenario.units.at(archer)["InitialFatigue"]="23";
        // The icon deliberately contradicts the data. All four effects, the
        // primary weapon and the affected unit must come from workbook columns.
        auto& tech=scenario.techniques.at(1);
        tech["Portrait"]="Armor.UVA"; tech["Effect1"]="24"; tech["FloatParam1"]="3";
        tech["Effect2"]="13"; tech["FloatParam2"]="1.5";
        tech["Effect3"]="21"; tech["FloatParam3"]="2";
        tech["Effect4"]="16"; tech["FloatParam4"]="0.5";
        auto cat=Catalog::build(scenario);
        MatchSetup setup; setup.scripted=true; setup.spawnWildlife=false; setup.fogOfWar=false; setup.players={{0,false},{3,false}};
        World w(cat,map,setup);
        int id=w.spawnUnit(0,archer,{20,16});
        check(w.get(id)->stamina==23,"InitialFatigue ignored at spawn");
        w.step();
        check(std::abs(w.get(id)->stamina-23-cat.unit(archer).recovery*Dt)<.001f,
              "Idle recovery did not start from workbook initial stamina");
        auto& study=cat.techniques.at(1); study.seconds=Dt;
        int building=w.placeBuilding(0,study.building,{50,50},true);
        w.players()[0].points=10;
        w.issue({Command::BuyTechnique,0,{},{},building,1}); w.step();
        check(std::abs(w.get(id)->maxHp-cat.unit(archer).hp*1.5f)<.01f,"Research did not change an existing eligible unit's HP");
        int recruit=w.spawnUnit(0,archer,{22,16}), other=w.spawnUnit(0,8,{26,16}), rival=w.spawnUnit(1,archer,{49,16});
        check(w.get(recruit)->maxHp==w.get(id)->maxHp && w.get(other)->maxHp==cat.unit(8).hp &&
              w.get(rival)->maxHp==cat.unit(archer).hp,"Research leaked to wrong unit or owner");
        w.get(id)->stance=Stance::StandGround; w.get(rival)->stance=Stance::Passive;
        require(std::hypot(w.get(id)->pos.x-w.get(rival)->pos.x,w.get(id)->pos.y-w.get(rival)->pos.y)>
            cat.unit(archer).missile.maxRange+2,"Technique fixture target is inside unresearched range");
        w.issue({Command::Attack,0,{id},{},rival}); w.step();
        auto shot=std::find_if(w.projectiles().begin(),w.projectiles().end(),[&](const auto& p){return p.source==id;});
        check(shot!=w.projectiles().end() && std::abs(shot->weapon.damage-2*cat.unit(archer).missile.damage)<.01f &&
              std::abs(shot->weapon.maxRange-3*cat.unit(archer).missile.maxRange)<.01f,"Researched primary weapon used unmodified damage/range");
        require(failures==0,"Campaign map, effect and workbook regressions");
        std::cout<<"archer_technique_ok hp="<<w.get(id)->maxHp<<" primary_damage="<<shot->weapon.damage
                 <<" primary_range="<<shot->weapon.maxRange<<'\n';
        // The installed Arrow Craftsmanship row has only the primary-range multiplier.
        auto installed=Catalog::build(rules);
        World stock(installed,map,setup);
        int bow=stock.spawnUnit(0,archer,{20,16}), target=stock.spawnUnit(1,archer,{39,16});
        stock.get(bow)->stance=Stance::StandGround; stock.get(target)->stance=Stance::Passive;
        const auto& craftsmanship=installed.techniques.at(1);
        int range=stock.placeBuilding(0,craftsmanship.building,{50,50},true);
        stock.players()[0].points=craftsmanship.yinyang;
        stock.issue({Command::Attack,0,{bow},{},target}); stock.step();
        require(stock.projectiles().empty(),"Unresearched Archer already reaches the extended-range target");
        stock.issue({Command::BuyTechnique,0,{},{},range,1});
        for (int i=0;i<=int(craftsmanship.seconds*TickHz)+2 && !stock.players()[0].techniques.contains(1);++i) stock.step();
        stock.issue({Command::Attack,0,{bow},{},target}); stock.step();
        require(!stock.projectiles().empty() && stock.projectiles().back().source==bow &&
                std::abs(stock.projectiles().back().weapon.maxRange-19.5f)<.001f &&
                stock.projectiles().back().weapon.damage==installed.unit(archer).missile.damage &&
                stock.get(bow)->maxHp==installed.unit(archer).hp,"Installed Arrow Craftsmanship changed the wrong stats");
        std::cout<<"arrow_craftsmanship_ok stock_range=15 researched_range=19.5\n";
    }
    {
        int failures=0;
        auto check=[&](bool passed,const char* why) { if (!passed) { ++failures; std::cerr<<why<<"\n"; } };
        MenuMotion motion;
        motion.advance(.05f,true,true);
        check(motion.pressAmount>0 && motion.pressAmount<1,"Menu press response snaps instead of easing");
        check(motion.emblemAngle>0,"Menu emblem phase did not advance");
        motion.advance(.05f,true,false);
        check(motion.pressAmount>0 && motion.pressAmount<1,"Menu release does not decay");
        motion.enter();
        check(motion.veil()>.2f,"Menu screen entry has no transition");
        const float start=motion.time;
        const float phase=motion.emblemAngle;
        motion.advance(1,false,false);
        check(motion.time==start,"Suspended menu clock advanced");
        check(motion.emblemAngle==phase,"Suspended emblem rotated");
        for (int i=0;i<60;++i) motion.advance(1.f/60.f,true,false);
        check(motion.veil()==0 && motion.pressAmount<.01f,"Menu transition did not settle");
        check(motion.emblemAngle>phase,"Emblem stayed still through 60 presented frames");
        const auto rotated=rotateMenuPoint(2,0,motion.emblemAngle);
        check(std::abs(std::hypot(rotated[0],rotated[1])-2)<.001f && rotated[1]>0,
              "Projected menu rotation changed radius or did not advance");
        std::vector<std::array<float,2>> decoration{{3,-2},{3.3f,-2}};
        for (int i=0;i<=16;++i) {
            float a=float(i)*MenuMotion::revolution/32.f;
            decoration.push_back({3+2*std::cos(a),-2+2*std::sin(a)});
        }
        auto center=circularMenuCenter(decoration);
        check(std::hypot(center[0]-3,center[1]+2)<.06f,"Circular menu art did not recover a displaced arc center");
        motion.point();
        motion.advance(.05f,true,true);
        check(motion.pointerOpacity>0 && motion.pointerOpacity<1,"Menu pointer does not fade");
        for (int i=0;i<600;++i) motion.advance(1.f/60.f,true,false);
        check(motion.emblemAngle>=0 && motion.emblemAngle<MenuMotion::revolution && motion.pointerOpacity==0,
              "Menu phase or pointer lifetime is unbounded");
        EffectLibrary fx(open("Effects/Effects.H2O"),open("Textures/Textures.H2O"));
        const auto* stone=fx.material("Projectiles/Stoneball.tga");
        check(stone && stone->image && stone->frames.size()==1,"Direct material art was not loaded");
        Archive ui(open("Interface/Interface.H2O"));
        ModelLibrary menuModels(ui);
        for (const char* name:{"Main_menu_yin.lmd","Main_menu_yang.lmd","Main_menu_ring.lmd"}) {
            std::vector<std::string> warnings;
            auto mesh=menuModels.load(name,name,warnings,true);
            check(warnings.empty() && !mesh.vertices.empty() && !mesh.indices.empty() &&
                  mesh.texture.w>0 && mesh.texture.h>0 && mesh.texture.rgba.size()==size_t(mesh.texture.w)*mesh.texture.h*4 &&
                  std::all_of(mesh.indices.begin(),mesh.indices.end(),[&](auto index){return index<mesh.vertices.size();}),
                  "Local menu mesh could not be projected with valid textured triangles");
        }
        auto cursor=parseUva(ui.read("Cursors/Cursor_Menu.UVA"));
        check(cursor.frames>0 && !cursor.texture.empty(),"Local menu cursor binding unavailable");
        for (const char* name:{"Effects/Flame_Glow.UVA","Effects/spark02.UVA"}) {
            auto a=parseUva(ui.read(name));
            check(a.frames>1 && a.interval>0 && a.frame(sequenceFrameIndex(a.frames,a.interval,a.interval*1.1f))!=a.frame(0),
                  "Menu atlas did not progress at its declared frame interval");
            check(sequenceFrameIndex(a.frames,a.interval,0)==0 && sequenceFrameIndex(a.frames,a.interval,-1)==0,
                  "Invalid menu clock advanced frames");
        }
        const auto* flame=fx.sprite("big flame.UVA");
        check(flame && flame->frames.size()>1 && flame->frame(0)!=flame->frame(flame->atlas.interval*1.1f),
              "Menu ambient effect does not animate");
        check(sequenceFrameIndex(4,.125f,.5f)==0,"Menu animation did not loop");
        require(failures==0,"Menu and projectile polish regressions");
    }
    {
        // Authored mono MS ADPCM block: two initial samples, two signed nibbles.
        Bytes wav;
        auto text4=[&](const char* s){wav.insert(wav.end(),s,s+4);};
        auto u16=[&](uint16_t v){wav.push_back(uint8_t(v)); wav.push_back(uint8_t(v>>8));};
        auto u32=[&](uint32_t v){u16(uint16_t(v)); u16(uint16_t(v>>16));};
        text4("RIFF"); u32(0); text4("WAVE"); text4("fmt "); u32(26);
        u16(2); u16(1); u32(44100); u32(88200); u16(8); u16(4);
        u16(8); u16(4); u16(1); u16(256); u16(0);
        text4("fact"); u32(4); u32(4); text4("data"); u32(8);
        wav.push_back(0); u16(16); u16(1000); u16(900); wav.push_back(0x11);
        uint32_t length=uint32_t(wav.size()-8); std::memcpy(wav.data()+4,&length,4);
        auto reader=[&](uint64_t at,size_t n){ require(at<=wav.size() && n<=wav.size()-at && n<=65536,"Invalid bounded read");
            return Bytes(wav.begin()+size_t(at),wav.begin()+size_t(at)+n); };
        WaveStream stream(reader,wav.size());
        require(stream.read(4)==std::vector<int16_t>({900,900,1000,1000}),"Initial ADPCM samples did not stream");
        require(stream.read(4)==std::vector<int16_t>({1016,1016,1032,1032}) && stream.eof(),"Incremental ADPCM data mismatch");
        require(stream.read(4).empty() && stream.read(4,true)==std::vector<int16_t>({900,900,1000,1000}),"Stream EOF/loop transition failed");
        Archive music(open("Sound/Music.H2O")); int checked=0;
        for (const auto& e:music.list()) {
            if (!canonical(e.path).ends_with(".wav") || e.raw!=e.stored) continue;
            WaveStream song([&](uint64_t at,size_t n){return music.readSlice(e.path,at,n);},e.raw);
            require(song.read(8192).size()==8192 && song.read(8192).size()==8192,"Local music chunk playback failed");
            if (++checked==3) break;
        }
        require(checked==3,"No three directly streamable local music tracks");
        Archive dialogue(open("Sound/Dialogue/Dragon_Dialogue.H2O")); bool spoken=false;
        for (const auto& e:dialogue.list()) {
            if (!canonical(e.path).ends_with(".wav")) continue;
            const auto encoded=dialogue.read(e.path);
            WaveStream line([&](uint64_t at,size_t n){return Bytes(encoded.begin()+size_t(at),encoded.begin()+size_t(at)+n);},encoded.size());
            size_t samples=0; bool audible=false;
            while (!line.eof()) {
                auto chunk=line.read(32768); require(!chunk.empty(),"Dialogue stalled before EOF");
                samples+=chunk.size();
                audible|=std::any_of(chunk.begin(),chunk.end(),[](int16_t v){return v!=0;});
            }
            require(audible && samples>0,"Decoded dialogue was silent"); spoken=true; break;
        }
        require(spoken,"No archive-linked speech stream checked");
        std::cout<<"bounded_audio_stream_ok local_tracks="<<checked<<"\n";
    }
    {
        Bytes sample;
        auto word=[&](uint32_t v){for (int i=0;i<4;++i) sample.push_back(uint8_t(v>>(i*8)));};
        auto wide=[&](const std::string& s){sample.push_back(0); word(uint32_t(s.size()+1));
            for (char c:s) {sample.push_back(uint8_t(c)); sample.push_back(0);} sample.push_back(0); sample.push_back(0);};
        word(15); word(4); wide("Emitter"); word(1); wide("Type"); word(1); wide("fixture.uva");
        auto parsed=parseLfx(sample);
        require(parsed.emitters==1 && parsed.spriteLayers.size()==1 && parsed.spriteLayers[0]=="fixture.uva","LFX tagged layer decode failed");
        sample.pop_back(); require(parseLfx(sample).spriteLayers.empty(),"Truncated LFX string accepted");
        EmitterSpec motion; motion.rate=4; motion.lifetime=1; motion.speed=2; motion.gravity=-1;
        motion.startScale=.5f; motion.endScale=1.5f;
        auto initial=sampleEmitter(motion,0,17), moving=sampleEmitter(motion,.6f,17);
        require(initial.size()==1 && moving.size()==3 && moving.back().age>.59f &&
                moving.back().offset.z>0 && moving.back().scale>initial[0].scale &&
                moving.back().alpha<initial[0].alpha,"Emitter rate, motion and curves did not change over lifetime");
        motion.rate=0; require(sampleEmitter(motion,1,9).empty(),"Disabled emitter produced particles");
        EffectLibrary effects(open);
        int loaded=0, animated=0;
        for (const auto& [id,row]:rules.effects) {
            if (!row.contains("FileName") || row.text("FileName").empty()) continue;
            const auto& layers=effects.effect(row.text("FileName"));
            if (layers.empty()) continue;
            ++loaded;
            for (const auto* s:layers) {
                require(s && s->image && !s->frames.empty(),"Unresolved LFX layer");
                if (s->frames.size()>1 && s->atlas.interval>0 && s->frame(0)!=s->frame(s->atlas.interval*1.1f)) ++animated;
            }
        }
        require(loaded>450 && animated>400,"Too few runtime local effect references decoded");
        auto rice=effects.sprite("World/Rice.UVA");
        require(rice && rice->frames.size()>=3,"World crop sheet failed");
        for (const auto& diagnostic:effects.warnings) std::cout<<"effect_diagnostic "<<diagnostic<<"\n";
        require(effects.sprite("./WORLD//Rice.UVA")==rice,"Normalized relative sprite lookup failed");
        require(!effects.sprite("../WORLD/Rice.UVA"),"Traversal path accepted");
        for (const char* name:{"smoke.UVA","big flame.UVA","Water_Ripple.uva","Arrow.UVA","spark02.UVA","Explosion_01.UVA"})
            require(effects.sprite(name)!=nullptr,std::string("Missing active world sprite: ")+name);
        for (const char* name:{"Blood_Spurt1.LFX","Healing_Glow.LFX","Water_Splash.LFX","Weapon_Spark.LFX","Poison.lfx"})
            require(!effects.effect(name).empty(),std::string("Missing active LFX layer: ")+name);
        std::cout<<"local_effect_layers_ok descriptors="<<loaded<<" animated_layers="<<animated
                 <<" unsupported_or_missing="<<effects.warnings.size()<<"\n";
    }
    auto catalog = Catalog::build(rules);
    Archive modelsArchive(open("Models/Models.H2O"));
    ModelLibrary lib(modelsArchive);
    std::map<std::string, Model> cache;
    catalog.measure(lib, {0, 2, 3, 5}, cache);
    {
        int loaded=0;
        for (const auto& [id,row]:rules.projectiles) {
            if (row.integer("ArtType")!=2) continue;
            auto m=rules.models.find(row.integer("ArtID"));
            if (m==rules.models.end()) continue;
            auto name=m->second.text("FileName");
            auto mesh=cache.find(canonical(name));
            if (!name.empty() && lib.find(name)) require(mesh!=cache.end() && !mesh->second.vertices.empty(),"Present projectile descriptor failed to load: "+name);
            if (mesh!=cache.end() && !mesh->second.vertices.empty()) ++loaded;
        }
        require(loaded>=20,"Declared projectile model references were not loaded into the runtime model cache");
        std::cout<<"projectile_mesh_bindings="<<loaded<<"\n";
        Projectile arc{0,1,2,Weapon{}, {10,20,3},{30,20,3},0,1};
        require(arc.posAt(.5f).z>3.f && arc.direction(0).z>0 && arc.direction(1).z<0,
                "Projectile arc lacks launch/descending pitch");
        for (float f:{0.f,.25f,.5f,.75f,1.f}) for (Vec3 axis:{Vec3{1,0,0},Vec3{0,1,0},Vec3{0,0,1}}) {
            const auto d=arc.direction(f);
            require(dot(alignDirection(axis,d).rotate(axis),d)>.999f,"Rigid projectile forward axis not aligned to 3D tangent");
        }
        require(dot(alignDirection({0,1,0},{0,-1,0}).rotate({0,1,0}),{0,-1,0})>.999f,"Antiparallel projectile alignment failed");
        require(catalog.projectileArt.size()==rules.projectiles.size(),"Missing projectile art row");
        const auto& crossbow=catalog.unit(21);
        require(crossbow.missile.valid() && crossbow.missile.cls==2 && crossbow.missile.projectile==22,
                "Installed crossbow weapon is not ballistic");
        require(!catalog.projectileArt.at(crossbow.missile.projectile).modelKey.empty(),
                "Installed crossbow bolt has no actual model");
        require(catalog.projectileArt.at(crossbow.missile.projectile).motionTrailBeam,
                "Declared crossbow motion trail flag is not bound");
        EffectLibrary effects(open("Effects/Effects.H2O"),open("Textures/Textures.H2O"));
        int models=0,materials=0,fx=0,streaks=0;
        int beams=0;
        for (const auto& [id,art]:catalog.projectileArt) {
            const auto& row=rules.projectiles.at(id);
            require(art.motionTrailBeam==(row.number("MotionTrailBeam")>0),"Projectile beam column lost in catalog");
            beams+=int(art.motionTrailBeam);
            Projectile shot{0,1,2,Weapon{}, {2,3,4},{12,17,5},0,1.3f};
            shot.weapon.gravity=float(row.number("Gravity"));
            for (float f:{0.f,.2f,.5f,.8f,1.f}) {
                auto p=shot.posAt(f),d=shot.direction(f);
                const auto wake=shot.trailPoints(f);
                require(dot(wake.front()-p,wake.front()-p)<1e-6f,"Projectile beam separated from head");
                auto back=shot.posAt(std::max(0.f,f-.15f/shot.flight));
                require(dot(wake.back()-back,wake.back()-back)<1e-6f,"Projectile beam did not follow age-clamped arc");
                for (size_t i=1;i<wake.size();++i) {
                    auto expected=shot.posAt(std::lerp(f,std::max(0.f,f-.15f/shot.flight),float(i)/float(wake.size()-1)));
                    require(dot(wake[i]-expected,wake[i]-expected)<1e-6f,"Projectile trail segment off curve");
                }
                require(std::isfinite(dot(d,d)) && dot(d,d)>.99f,"Nonfinite projectile tangent");
                if (!art.modelKey.empty())
                    require(dot(alignDirection(art.axis,d).rotate(art.axis),d)>.999f,"Installed projectile model axis misaligned");
                for (Vec3 view:{Vec3{0,0,1},d}) {
                    auto quad=directionalQuad(p,d,view,.8f,.2f);
                    require(dot(normalized(quad[1]-quad[0]),d)>.999f &&
                            dot(quad[3]-quad[0],quad[3]-quad[0])>.03f &&
                            std::abs(dot(quad[1]-quad[0],quad[3]-quad[0]))<.001f,
                            "Directional fallback geometry collapsed or did not align");
                }
            }
            if (!art.modelKey.empty()) { require(cache.contains(art.modelKey) && !cache.at(art.modelKey).vertices.empty(),"Empty projectile mesh"); ++models; }
            else if (art.artType==1 && art.artId>=0) {
                require(!art.material.empty(),"Material row was not bound");
                auto* image=art.uva.empty()?nullptr:effects.sprite(art.uva);
                if (!image) image=effects.material(art.material);
                require(image && image->image && !image->frames.empty(),"Declared projectile material unavailable: "+art.material);
                ++materials;
            } else {
                int effect=art.artType==0 && art.artId>=0?art.artId:art.inFlightEffect;
                if (auto it=rules.effects.find(effect); it!=rules.effects.end() && !effects.effect(it->second.text("FileName")).empty()) ++fx;
                else ++streaks;
            }
        }
        require(!catalog.projectileArt.at(17).modelKey.empty(),"Missing model has no installed compatible alternate");
        require(catalog.projectileArt.at(27).modelKey.empty(),"Dummy row unexpectedly received a fabricated model");
        require(models+materials+fx+streaks==int(rules.projectiles.size()) && materials>0 && fx>0 && streaks>0,
                "Full projectile visual routes not covered");
        std::cout<<"projectile_visual_coverage rows="<<rules.projectiles.size()<<" models="<<models<<" materials="<<materials
                 <<" effects="<<fx<<" streaks="<<streaks<<" beams="<<beams<<"\n";
    }
    {
        int poses=0,clips=0,moving=0;
        std::vector<Vertex> a,b;
        std::set<std::string> checked;
        for (const auto& [id,key]:catalog.modelOf) {
            if (!checked.insert(key).second) continue;
            const auto& m=cache.at(key);
            for (const auto& part:m.parts) require(uint64_t(part.first)+part.count<=m.indices.size(),"Unit attachment range exceeds index buffer");
            if (!m.rig) continue;
            for (int i=0;i<int(Anim::Count);++i) {
                auto anim=Anim(i);
                if (!m.hasClip(anim)) continue;
                const auto& clip=m.rig->clip(anim);
                ++clips; bool deforms=false;
                m.sample(0,anim,a);
                for (float fraction:{.25f,.5f,.75f,1.f}) {
                    m.sample(clip.duration*fraction,anim,b); ++poses;
                    require(a.size()==b.size(),"Unit pose changed vertex count");
                    for (size_t j=0;j<b.size();++j) {
                        auto p=b[j].p, n=b[j].n;
                        require(std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&
                                std::isfinite(n.x)&&std::isfinite(n.y)&&std::isfinite(n.z),"Nonfinite unit animation vertex: "+key);
                        deforms|=dot(p-a[j].p,p-a[j].p)>.0001f;
                    }
                }
                moving+=deforms;
                if (anim==Anim::Missile || anim==Anim::Melee || anim==Anim::MntMissile || anim==Anim::MntMelee) {
                    BonePalette end,held;
                    m.pose(clip.duration,anim,end); m.pose(clip.duration+.17f,anim,held);
                    require(end.shifts.size()==held.shifts.size(),"Attack pose palette size changed");
                    bool same=true;
                    for (size_t j=0;j<end.shifts.size();++j) {
                        auto d=end.shifts[j]-held.shifts[j];
                        same&=dot(d,d)<1e-5f && std::abs(end.rotations[j].w-held.rotations[j].w)<1e-4f;
                    }
                    require(same,"One-shot attack animation restarted before a new attack: "+key);
                }
            }
        }
        require(poses>1000 && moving>100,"Unit animation coverage unexpectedly small");
        std::cout<<"unit_animation_audit clips="<<clips<<" samples="<<poses<<" moving="<<moving<<"\n";
    }

    // Exercise actual runtime-loaded rigid lifecycle clips, including a static
    // zero-duration ruin. Each state must draw its own physical attachments.
    {
        int constructs=0, destructions=0, ruins=0;
        for (const auto& [id,key] : catalog.buildingModelOf) {
            const auto& m=cache.at(key);
            if (!m.rig || !m.rig->rigidBuilding) continue;
            for (Anim a : {Anim::BldgConstruct,Anim::BldgDestroy,Anim::BldgRuins}) {
                if (!m.hasClip(a)) continue;
                const auto& clip=m.rig->clip(a);
                require(std::any_of(m.parts.begin(),m.parts.end(),[&](const auto& p){ return p.visible(a,1.f) && !p.visible(Anim::Idle,1.f); }),
                        "Lifecycle clip has no visible lifecycle mesh: "+key);
                if (a==Anim::BldgConstruct) ++constructs;
                if (a==Anim::BldgDestroy) ++destructions;
                if (a==Anim::BldgRuins) ++ruins;
                BonePalette begin,end,held;
                m.pose(0,a,begin); m.pose(clip.duration,a,end); m.pose(clip.duration+10,a,held);
                require(end.shifts.size()==m.rig->parents.size(),"Lifecycle palette size");
                for (size_t j=0;j<held.shifts.size();++j) {
                    require(std::isfinite(end.shifts[j].x) && std::isfinite(end.shifts[j].z),"Nonfinite lifecycle bone");
                    auto d=end.shifts[j]-held.shifts[j];
                    require(dot(d,d)<1e-6f,"Lifecycle clip looped past its end");
                }
            }
        }
        require(constructs>=30 && destructions>=40 && ruins>=40,"Building lifecycle clips missing");
        auto dojo=lib.load("D_Dojo.lmd","Dojo",catalog.warnings);
        std::vector<Vertex> start,end;
        // Compare a real intermediate pose to its end, after removing the
        // shared model-position translation (which is not construction motion).
        dojo.sample(dojo.rig->clip(Anim::BldgConstruct).duration*.5f,Anim::BldgConstruct,start);
        dojo.sample(dojo.rig->clip(Anim::BldgConstruct).duration,Anim::BldgConstruct,end);
        bool moved=false;
        for (size_t i=0;i<start.size();++i) moved|=dot(end[i].p-start[i].p,end[i].p-start[i].p)>.01f;
        require(moved,"Construction progress did not advance real piece geometry");
        std::cout<<"building_clips_ok construction="<<constructs<<" destruction="<<destructions<<" ruins="<<ruins<<"\n";
    }
    {
        Map hill; hill.width=hill.height=80; hill.tiles.resize(80*80);
        for (int y=0;y<hill.height;++y) for (int x=0;x<hill.width;++x)
            hill.tiles[size_t(y)*hill.width+x].z=6.f*std::sin(float(x)*.13f)+3.f*std::cos(float(y)*.12f);
        Camera c; c.focus={80,80,0}; c.aspect=2400.f/1080.f; c.clamp(hill);
        Vec2 from{.43f,.38f}, to{.62f,.56f};
        auto target=c.toGround(from,hill);
        c.pan(from,to,hill);
        auto screen=c.toScreen(target);
        require(std::hypot(screen.x-to.x,screen.y-to.y)<.0005f,"Terrain pan did not lock to finger");
        auto pinch=c.toGround({.37f,.63f},hill);
        c.zoom(1.6f); c.yaw-=.35f; c.anchor(pinch,{.37f,.63f},hill);
        screen=c.toScreen(pinch);
        require(std::hypot(screen.x-.37f,screen.y-.63f)<.0005f,"Pinch/twist lost midpoint anchor");
        require(std::abs(c.focus.z-hill.floor(c.focus.x,c.focus.y))<1e-5f,"Camera focus left terrain");
        std::cout<<"camera_anchor_ok\n";
    }
    {
        Map flat; flat.width=flat.height=16; flat.tiles.resize(16*16);
        Grid grid; grid.build(flat);
        grid.addBlock({9,9},{10,10},1);
        require(grid.clear({9.5f,10.5f},{10.f,10.f}),
                "A segment that ends on a corner crossed the adjacent blocked cell");
        require(!grid.clear({9.5f,10.5f},{10.5f,9.5f}),
                "A segment passed diagonally through the corner of a blocked cell");
    }
    {
        // Ground outlines follow both edges over a non-flat synthetic map,
        // and damage feedback is tied to integrity, independently of fire.
        Map slope; slope.width=slope.height=24; slope.tiles.resize(24*24);
        for (int y=0;y<slope.height;++y) for (int x=0;x<slope.width;++x)
            slope.tiles[size_t(y)*slope.width+x].z=float(x)*.45f+float(y)*.28f;
        const Vec2 center{20,20};
        const auto ring=groundRingMesh(slope,center,5.f);
        float minZ=ring.front().p.z,maxZ=minZ;
        for (const auto& v : ring) {
            require(std::abs(v.p.z-slope.floor(v.p.x,v.p.y)-.10f)<1e-5f,
                    "Ground marker vertex does not conform to terrain");
            const float distance=std::hypot(v.p.x-center.x,v.p.y-center.y);
            require(std::abs(distance-5.f)<1e-4f || std::abs(distance-4.1f)<1e-4f,
                    "Ground marker ring edge has the wrong radius");
            minZ=std::min(minZ,v.p.z); maxZ=std::max(maxZ,v.p.z);
        }
        require(maxZ-minZ>1.f,"Ground marker stayed flat on a slope");
        require(damageSmoke(.501f,true,true)==DamageSmoke::None &&
                damageSmoke(.5f,true,true)==DamageSmoke::Light &&
                damageSmoke(.251f,true,true)==DamageSmoke::Light &&
                damageSmoke(.25f,true,true)==DamageSmoke::Heavy,
                "Building damage smoke thresholds are incorrect");
        require(damageSmoke(.1f,false,true)==DamageSmoke::None &&
                damageSmoke(.1f,true,false)==DamageSmoke::None,
                "Construction or ruins were mistaken for damaged buildings");
        require(buildingHitShake(-.01f,20)==0 && buildingHitShake(.28f,20)==0 &&
                std::abs(buildingHitShake(.035f,20))>.01f &&
                std::abs(buildingHitShake(.175f,20))<std::abs(buildingHitShake(.035f,20)),
                "Building hit shake did not decay within its short lifetime");
        std::cout<<"terrain_ring_and_damage_feedback_ok\n";
    }
    {
        Camera c; c.focus={60,60,0}; c.aspect=2400.f/1080.f;
        const Vec2 r=c.right(), f=c.forward();
        require(std::abs(r.x-1)<1e-5f && std::abs(r.y)<1e-5f &&
                std::abs(f.x)<1e-5f && std::abs(f.y-1)<1e-5f,"Default camera axes disagree with north-up minimap");
        const Vec2 top=c.toScreen({60,70,0}), bottom=c.toScreen({60,50,0});
        const Vec2 right=c.toScreen({70,60,0}), left=c.toScreen({50,60,0});
        require(top.y<.5f && bottom.y>.5f && right.x>.5f && left.x<.5f &&
                std::abs(top.x-.5f)<1e-5f && std::abs(right.y-.5f)<1e-5f,
                "Four compass directions disagree with the projected screen");
        MinimapView view{20,30,250,250,128,128};
        const Vec2 center=view.pixel({c.focus.x,c.focus.y});
        for (Vec2 offset : {Vec2{15,0},Vec2{-15,0},Vec2{0,15},Vec2{0,-15}}) {
            Vec2 wanted{center.x+offset.x,center.y+offset.y}, world=view.world(wanted);
            auto projected=c.toScreen({world.x,world.y,0});
            Vec2 roundtrip=view.pixel(world);
            require(std::hypot(roundtrip.x-wanted.x,roundtrip.y-wanted.y)<.001f,
                    "Minimap tap did not round-trip");
            require((offset.x==0 ? std::abs(projected.x-.5f)<1e-5f : (projected.x-.5f)*offset.x>0) &&
                    (offset.y==0 ? std::abs(projected.y-.5f)<1e-5f : (projected.y-.5f)*offset.y>0),
                    "Minimap target projects in the wrong direction");
        }
        Vec2 tl=view.pixel(c.groundAtFocusPlane({0,0})), br=view.pixel(c.groundAtFocusPlane({1,1}));
        Vec2 tr=view.pixel(c.groundAtFocusPlane({1,0})), bl=view.pixel(c.groundAtFocusPlane({0,1}));
        require(tl.x<tr.x && tl.y<bl.y && std::abs(tl.y-tr.y)<.001f && std::abs(tl.x-bl.x)<.001f &&
                std::hypot((tl.x+br.x)*.5f-center.x,(tl.y+br.y)*.5f-center.y)<.001f,
                "North-up viewport is not an upright centered rectangle");
        c.yaw=.5f;
        auto corner=c.groundAtFocusPlane({0,0});
        auto projected=c.toScreen({corner.x,corner.y,c.focus.z});
        require(std::hypot(projected.x,projected.y)<1e-5f,"Rotated viewport no longer corresponds to the 3D camera");
        std::cout<<"minimap_axes_ok four_directions\n";
    }
    for (int clan : {0,2,3,5}) {
        const auto& peasant=cache.at(catalog.modelOf.at(rules.peasants.at(clan)));
        for (auto [anim,suffix] : std::initializer_list<std::pair<Anim,const char*>>{
                {Anim::Build,"_build_00"},{Anim::Harvest,"_riceharv_00"},{Anim::RiceWalk,"_ricewalk_00"},
                {Anim::RiceIdle,"_riceidle_00"},{Anim::WaterWalk,"_watwalk_00"},{Anim::WaterIdle,"_watidle_00"},
                {Anim::WaterGather,"_watnat_00"},{Anim::WaterWell,"_watwell_00"},
                {Anim::WaterPour,"_watpour_00"},{Anim::WaterThrow,"_watthrow_00"}}) {
            require(peasant.hasClip(anim) && peasant.rig->clip(anim).name.ends_with(suffix),"Wrong peasant clip for clan "+std::to_string(clan));
            BonePalette first,later;
            peasant.pose(0,anim,first); peasant.pose(peasant.rig->clip(anim).duration*.63f,anim,later);
            require(first.rotations.size()==later.rotations.size() && !later.rotations.empty(),"Work clip sample missing bones");
        }
        for (auto carry : {Model::CarryRice,Model::CarryWater})
            require(std::any_of(peasant.parts.begin(),peasant.parts.end(),[&](const auto& p){ return p.need&carry; }),
                    "Peasant descriptor carry attachment missing for clan "+std::to_string(clan));
        auto count=[&](Anim anim,uint8_t carry) {
            uint8_t show=Model::workProps(anim,1000,1000);
            return std::count_if(peasant.parts.begin(),peasant.parts.end(),[&](const auto& p){
                return (p.need&carry) && (show&p.need)==p.need && !(show&p.forbid) && p.visible(anim,1);
            });
        };
        require(count(Anim::RiceWalk,Model::CarryRice)>0 && count(Anim::RiceWalk,Model::CarryWater)==0,
                "Rice transport drew wrong peasant carry attachment");
        require(count(Anim::WaterGather,Model::CarryWater)>0 && count(Anim::WaterGather,Model::CarryRice)==0,
                "Water gathering drew wrong peasant carry attachment");
        require(count(Anim::Build,Model::CarryRice)==0 && count(Anim::Build,Model::CarryWater)==0,
                "Build failed to hide conflicting carry attachment");
    }
    std::cout<<"peasant_work_models_ok clans=4\n";

    // 1. Verify Serpent Metal Shop gear + Lotus Crypt gear + Wolf Cairn gear + Hero DefaultBattleGear!
    int serpentShop = rules.buildingCode("BUILDING_S_METALSHOP");
    int metalGears = 0, heroGears = 0;
    for (const auto& [id, g] : catalog.gear) if (g.building == serpentShop) ++metalGears;
    require(metalGears >= 8, "Serpent Metal Shop battle gears missing: " + std::to_string(metalGears));
    for (const auto& [id, u] : catalog.units) if (u.hero && !u.gear.empty()) ++heroGears;
    require(heroGears >= 18, "Hero default battle gears missing: " + std::to_string(heroGears));
    std::cout << "gear_ok serpent_metalshop=" << metalGears << " heroes_with_gear=" << heroGears
              << " techniques=" << catalog.techniques.size() << "\n";

    // 2. Verify 4-player 2v2 Teams + Wild Horses + Watchtower Garrisoning + Town Square Upgrade!
    auto terrain = loadTerrain(open, "[ZE] Crescent Island.bre");
    MatchSetup setup;
    setup.slots = {
        {0, false, 0, 0, "Dragon P1"},
        {3, true,  0, 1, "Serpent Ally"},
        {2, true,  1, 4, "Lotus Enemy"},
        {5, true,  1, 2, "Wolf Enemy"},
    };
    setup.seed = 42;
    World w(catalog, terrain.map, setup);
    require(w.players().size() == 4, "Expected 4 players");
    // A notification must never read a nonexistent viewer's fog buffer.
    require(!w.visible(-1,{20,20}) && !w.explored(-1,{20,20}),
            "Negative viewer accessed fog storage");
    require(!w.visible(1000000,{20,20}) && !w.explored(1000000,{20,20}),
            "Oversized viewer accessed fog storage");
    {
        auto unit=std::find_if(w.entities().begin(),w.entities().end(),[](const Entity& e) {
            return e.kind==Kind::Unit && e.owner==0 && e.alive;
        });
        require(unit!=w.entities().end(),"No unit for event feedback regression");
        Event event{Event::Trained,0,unit->id,unit->pos,unit->type};
        auto inspect=[&](const Event& e,int viewer=0) {
            return inspectEventFeedback(w,terrain.map,e,viewer);
        };
        auto valid=inspect(event);
        require(!valid.issue && valid.unit && valid.unit->type==unit->type && valid.subject==&*unit,
                "Valid training feedback rejected");
        // Exercise every reported training output ID with two accumulated
        // points, including the output mentioned in the intermittent report.
        const int previousPoints=w.players()[0].points;
        w.players()[0].points=2;
        for (const auto& [id,kind] : catalog.units) {
            Event trained{Event::Trained,0,unit->id,unit->pos,id};
            auto result=inspect(trained);
            require(!result.issue && result.unit==&kind && result.viewer->points==2,
                    "Training feedback rejected catalog output "+std::to_string(id));
        }
        w.players()[0].points=previousPoints;
        auto invalid=event;
        invalid.entity=-1;
        require(inspect(invalid).issue,"Negative event entity accepted");
        invalid.entity=1000000;
        require(inspect(invalid).issue,"Oversized event entity accepted");
        invalid=event; invalid.value=1000000;
        require(inspect(invalid).issue,"Invalid training output accepted");
        invalid=event; invalid.player=1000000;
        require(inspect(invalid).issue && inspect(event,-1).issue &&
                inspect(event,1000000).issue,"Out-of-bounds event/viewer player accepted");
        // Same-tick deaths must retain their original record for hit/death FX.
        unit->alive=false;
        Event death{Event::Died,0,unit->id,unit->pos,unit->type};
        require(!inspect(death).issue && inspect(death).subject==&*unit,
                "Dead entity record was lost");
        Event hit{Event::Hit,0,unit->id,unit->pos,0,10.f,{1,0}};
        require(!inspect(hit).issue,"Valid hit feedback rejected");
        hit.pos={std::numeric_limits<float>::quiet_NaN(),0};
        require(inspect(hit).issue,"Nonfinite hit position accepted");
        hit.pos=unit->pos; hit.damage=std::numeric_limits<float>::infinity();
        require(inspect(hit).issue,"Nonfinite hit damage accepted");
        Event damage{Event::Damage,0,unit->id,{std::numeric_limits<float>::quiet_NaN(),20},1,5};
        require(inspect(damage).issue,"Invalid damage position was accepted by attack alert feedback");
        unit->alive=true;
        Map broken; broken.width=broken.height=4; broken.tiles.resize(1);
        require(!broken.tryFloor(1,1) && broken.floor(1,1)==0,
                "Truncated terrain storage was accessed");
        require(!broken.tryFloor(std::numeric_limits<float>::infinity(),0),
                "Nonfinite terrain coordinate accepted");
        require(terrain.map.tryFloor(unit->pos.x,unit->pos.y).has_value(),
                "Valid terrain sample rejected");
        SoundBank bank(rules);
        require(bank.speech(1000000,SoundBank::Voice::Death,0).empty() &&
                bank.impact(1000000,true,0).empty() &&
                bank.clanEffect(1000000,"SFXBuildingComplete",0).empty(),
                "Absent audio identifiers were not handled safely");
        size_t cursor=0; int16_t sample=0;
        require(!nextPcmSample({},cursor,true,sample),"Empty looping PCM was read");
        require(audioCacheKey("sfx","shared.wav")!=audioCacheKey("speech","shared.wav"),"Audio archive cache aliases distinct clips");
        const std::array<float,6> mixed{62000.f,31000.f,-93000.f,-31000.f,1000.f,500.f};
        std::array<int16_t,6> limited{}; float limiter=1.f;
        limitStereo(mixed,limited,limiter);
        require(limited[0]==31000 && limited[1]==15500 && limited[2]==-31000 &&
                std::abs(int(limited[3])+10333)<=1 && limited[4]>0 && limited[4]<1000 &&
                std::abs(int(limited[4])-2*int(limited[5]))<=1,"Stereo limiter clipped/distorted channel balance");
        const std::array<int16_t,2> pcm{17,-31};
        require(nextPcmSample(pcm,cursor,false,sample) && sample==17 &&
                nextPcmSample(pcm,cursor,false,sample) && sample==-31 &&
                !nextPcmSample(pcm,cursor,false,sample) &&
                nextPcmSample(pcm,cursor,true,sample) && sample==17,
                "PCM cursor bounds/loop regression");
        std::cout<<"event_feedback_bounds_ok\n";
    }
    require(!w.isEnemy(0, 1) && w.isEnemy(0, 2) && w.isEnemy(0, 3), "Team hostility mismatch");
    int wildHorses = 0;
    for (const auto& e : w.entities()) if (e.alive && e.owner < 0 && e.type == catalog.horseWildType) ++wildHorses;
    std::cout << "multiplayer_4p_ok wild_horses=" << wildHorses << " spawns=" << terrain.map.spawns.size() << "\n";

    // Step 20 ticks and verify deterministic stateHash
    for (int i = 0; i < 20; ++i) w.step();
    uint64_t h1 = w.stateHash();
    World w2(catalog, terrain.map, setup);
    for (int i = 0; i < 20; ++i) w2.step();
    require(h1 == w2.stateHash(), "Simulation determinism mismatch!");
    std::cout << "determinism_ok hash=" << std::hex << h1 << std::dec << "\n";

    int parityFailures=0;
    auto check=[&](bool ok,const char* msg) { if (!ok) { ++parityFailures; std::cerr << msg << "\n"; } };
    // Combat geometry is tested independently of the catalog's armor and terrain
    // modifiers: an identical hit changes only the direction of approach.
    {
        Entity attacker, defender;
        attacker.type=defender.type=rules.peasants.at(0);
        attacker.owner=0; defender.owner=2;
        defender.pos={20,20}; defender.facing=0;
        Weapon hit; hit.type=0; hit.damage=10;
        attacker.pos={21,20};
        const float front=w.multiplier(attacker,defender,hit);
        attacker.pos={20,21};
        check(std::abs(w.multiplier(attacker,defender,hit)-front*1.15f)<.001f,
                "Side attack must increase damage by 15%");
        attacker.pos={19,20};
        check(std::abs(w.multiplier(attacker,defender,hit)-front*1.30f)<.001f,
                "Rear attack must increase damage by 30%");
    }

    // Small, flat authored-in-test arena: no original map geometry, fog or AI
    // can affect the results. Use otherwise identical passive targets.
    {
        Map arena; arena.width=arena.height=65;
        arena.tiles.resize(size_t(arena.width)*arena.height);
        arena.composition.fill(int8_t(Ground::Grass));
        Catalog testCatalog=catalog;
        constexpr int fighterType=10000, explosiveType=10001, structureType=10002;
        UnitKind fighter; fighter.type=fighterType; fighter.hp=100; fighter.walk=3;
        fighter.los=8; fighter.ground.fill(1); fighter.melee.type=0;
        fighter.melee.cls=1; fighter.melee.damage=10; fighter.melee.maxRange=1;
        fighter.melee.recovery=1; fighter.melee.damageClass=-1;
        testCatalog.units[fighterType]=fighter;
        auto explosive=fighter; explosive.type=explosiveType; explosive.melee.aoe=4;
        testCatalog.units[explosiveType]=explosive;
        BuildingKind structure; structure.type=structureType; structure.hp=100;
        structure.lo={-1,-1}; structure.hi={1,1}; structure.flammability=1;
        testCatalog.buildings[structureType]=structure;
        MatchSetup ms; ms.players={{0,false},{3,false}};
        ms.fogOfWar=false; ms.spawnWildlife=false; ms.town=ms.army=2;
        auto advance=[](World& world,int ticks) { for (int i=0;i<ticks;++i) world.step(); };
        auto spawn=[&](World& world,int player,int type,Vec2 pos,bool passive=false) {
            int id=world.spawnUnit(player,type,pos);
            if (passive) world.issue({Command::SetStance,player,{id},{},-1,int(Stance::Passive)});
            return id;
        };
        {
            World invalid(testCatalog,arena,ms);
            check(!invalid.canPlace(0,structureType,{std::numeric_limits<float>::quiet_NaN(),60}),"Nonfinite building placement was accepted");
            check(invalid.grid().path({60,60},{std::numeric_limits<float>::quiet_NaN(),60}).empty(),"Path planner returned invalid waypoint");
            int worker=spawn(invalid,0,rules.peasants.at(0),{60,60},true);
            invalid.issue({Command::Gather,0,{worker},{},-1,int(Resource::Water)});
            advance(invalid,60);
            check(invalid.get(worker)->carryWater==0,"Worker harvested water on a completely dry map");
            auto well=structure; well.type=10004; well.well=true; testCatalog.buildings[well.type]=well;
            invalid.placeBuilding(0,well.type,{64,60},true);
            advance(invalid,120);
            check(invalid.get(worker)->carryWater>0 || invalid.get(worker)->order==Order::Deliver,"Waiting worker failed to resume when a well became available");
        }
        {
            auto missile=fighter; missile.type=10003; missile.missile=missile.melee;
            missile.missile.cls=2; missile.missile.maxRange=16; missile.missile.projectileSpeed=8;
            missile.releaseHeight=2.4f; testCatalog.units[missile.type]=missile;
            testCatalog.buildings[structureType].bodyHeight=3.5f;
            World ranged(testCatalog,arena,ms);
            int shooter=spawn(ranged,0,missile.type,{54,60});
            int target=ranged.placeBuilding(1,structureType,{62,60},true);
            ranged.issue({Command::Attack,0,{shooter},{},target}); ranged.step();
            check(!ranged.projectiles().empty(),"Ranged attack failed to launch");
            if (!ranged.projectiles().empty()) {
                const auto& shot=ranged.projectiles().front();
                check(std::abs(shot.from.z-2.4f)<.01f && std::abs(shot.to.z-3.5f)<.01f,
                      "Ranged projectile did not use measured release and target body heights");
                check(ranged.get(shooter)->anim==Anim::Missile && std::cos(ranged.get(shooter)->facing)>.99f,
                      "Ranged projectile release did not start missile animation facing target");
                auto hash=ranged.stateHash();
                // Test an in-flight state divergence before it can affect HP.
                auto& modified=const_cast<Projectile&>(shot);
                modified.to.z+=.75f;
                check(hash!=ranged.stateHash(),"Lockstep hash ignored an active projectile trajectory");
                modified.to.z-=.75f;
                auto before=ranged.get(target)->hp;
                check(ranged.transferMissionEntity(target,0),"Could not transfer target while projectile was airborne");
                advance(ranged,40);
                check(ranged.get(target)->hp==before,"Projectile or continued attack damaged a newly allied target");
            }
        }
        {
            // Installed ranged unit binding, independent flat arena. Neither
            // a synthetic weapon nor another projectile can satisfy this test.
            World ranged(testCatalog,arena,ms);
            int shooter=spawn(ranged,0,21,{54,60});
            int target=spawn(ranged,1,fighterType,{63,60},true);
            float health=ranged.get(target)->hp;
            ranged.issue({Command::Attack,0,{shooter},{},target}); ranged.step();
            check(!ranged.projectiles().empty() && ranged.get(target)->hp==health,
                  "Crossbow did not produce a delayed airborne shot");
            if (!ranged.projectiles().empty()) {
                const auto shot=ranged.projectiles().front();
                check(shot.weapon.projectile==22 && shot.flight>Dt && shot.from.z>.5f && shot.to.z>.3f &&
                      shot.posAt(.5f).z>(shot.from.z+shot.to.z)*.5f &&
                      ranged.get(shooter)->anim==Anim::Missile,
                      "Crossbow shot lost the model binding, arc, body heights or release animation");
                advance(ranged,2);
                check(ranged.get(target)->hp==health,"Crossbow dealt hitscan damage before arrival");
                advance(ranged,int(std::ceil(shot.flight/Dt))+2);
                check(ranged.get(target)->hp<health,"Crossbow bolt never dealt damage on arrival");
            }
        }
        {
            Map separated=arena;
            separated.water[99]=10.f;
            for (int y=0;y<separated.height;++y)
                for (int x=30;x<=33;++x) separated.tiles[size_t(y)*separated.width+x].water=99;
            World unreachable(testCatalog,separated,ms);
            int worker=spawn(unreachable,0,rules.peasants.at(0),{54,60},true);
            int site=unreachable.placeBuilding(0,structureType,{76,60},false);
            unreachable.issue({Command::Repair,0,{worker},{},site}); advance(unreachable,240);
            check(unreachable.get(site)->progress==0,"Unreachable worker remotely constructed a building across water");
        }
        {
            Map slope=arena;
            for (int y=0;y<slope.height;++y) for (int x=0;x<slope.width;++x)
                slope.tiles[size_t(y)*slope.width+x].z=float(x)*.3f;
            World separated(testCatalog,slope,ms);
            int a=spawn(separated,0,fighterType,{60,60},true);
            int b=spawn(separated,0,fighterType,{60.15f,60},true);
            advance(separated,4);
            for (int id:{a,b}) {
                const auto* e=separated.get(id);
                check(std::abs(e->z-slope.floor(e->pos.x,e->pos.y))<1e-5f,"Unit separation left stale ground elevation");
            }
        }
        World flank(testCatalog,arena,ms);
        int a=spawn(flank,0,fighterType,{59,60});
        int b=spawn(flank,1,fighterType,{60,60},true);
        flank.get(b)->facing=0;
        flank.issue({Command::Attack,0,{a},{},b}); flank.step();
        check(std::abs(flank.get(b)->hp-87)<.01f,"Rear strike did not reduce target HP by 13");
        check(std::cos(flank.get(b)->facing)<-.99f,"Defender did not turn to attacker");
        check(std::any_of(flank.events.begin(),flank.events.end(),[&](const auto& ev) {
            return ev.type==Event::Hit && ev.entity==b && std::abs(ev.damage-13)<.01f && ev.direction.x>.99f;
        }),"Melee hit feedback did not carry actual damage and impact direction");
        check(std::any_of(flank.events.begin(),flank.events.end(),[&](const auto& ev) {
            return ev.type==Event::Damage && ev.entity==b && ev.player==1 && std::abs(ev.damage-13)<.01f;
        }),"Authoritative damage did not notify defender");
        ControlGroups groups;
        int peer=spawn(flank,0,fighterType,{58,60}); spawn(flank,0,fighterType,{90,90});
        groups.assign(0,flank,0,{b,a,peer,a});
        check(groups.recall(0,flank,0)==std::vector<int>({a,peer}),"Control group accepted hostile/duplicate units");
        check(visibleSameType(flank,0,fighterType,[](const Entity& e){return e.pos.x<70;})==std::vector<int>({a,peer}),"Same-type screen selection included offscreen/hostile units");
        flank.destroy(peer);
        check(groups.recall(0,flank,0)==std::vector<int>({a}) && groups.recall(4,flank,0).empty(),"Control group retained dead units or accepted invalid slot");
        AttackAlerts alerts;
        check(!alerts.notify(0,{1,2},false,10) && !alerts.active(0),"Onscreen hit raised offscreen warning");
        check(alerts.notify(1,{3,4},true,10) && alerts.active(1) && !alerts.notify(2,{5,6},true,10) && alerts.point.x==3,
              "Offscreen damage warning failed throttling");
        check(alerts.notify(6,{7,8},true,10) && alerts.point.x==7 && !alerts.active(15),"Alert did not refresh/expire");
        const auto alertFace=mobileChipFace(260,62,false), groupFace=mobileChipFace(100,80,true);
        check(alertFace.x==260 && alertFace.y==62,"Attack alert painted a tiny square instead of its full touch rectangle");
        check(groupFace.x==groupFace.y && groupFace.x<80,"Numbered control group badge lost its compact square face");
        MobileSettings prefs; prefs.volume={.8f,.2f,.4f,.9f}; prefs.pan=.75f; prefs.zoom=1.5f; prefs.fps=true;
        auto roundtrip=MobileSettings::decode(prefs.encode());
        check(roundtrip.encode()==prefs.encode(),"Mobile settings roundtrip changed preferences");
        auto settingsPath=(std::filesystem::temp_directory_path()/"br-pack6-settings-test.txt").string();
        writeMissionFile(settingsPath,prefs.encode());
        check(MobileSettings::decode(readMissionFile(settingsPath)).encode()==prefs.encode(),"Mobile settings file persistence failed");
        std::filesystem::remove(settingsPath);
        bool invalid=false; try { MobileSettings::decode("MOBILE-SETTINGS 1 -1 0 0 0 1 1 1"); } catch (...) { invalid=true; }
        check(invalid,"Invalid mobile settings accepted");
        {
            SkirmishConfig cfg; cfg.map="fixture.bre"; cfg.profile="generic"; cfg.setup=ms;
            cfg.setup.players={{0,false},{3,true}}; cfg.setup.seed=913;
            World original(testCatalog,arena,cfg.setup);
            std::vector<Brain> brains; brains.emplace_back(1,Profile{});
            std::vector<MissionJournalEntry> journal;
            int unit=-1; for (auto& e:original.entities()) if (e.owner==0 && e.kind==Kind::Unit) {unit=e.id;break;}
            check(unit>=0,"Missing skirmish replay unit");
            Command move{Command::Move,0,{unit},{30,30}};
            journal.push_back({original.tick(),move}); original.issue(move);
            for (int t=0;t<50;++t) { for(auto& brain:brains) brain.update(original); original.step(); original.events.clear(); }
            Command stop{Command::Stop,0,{unit}}; journal.push_back({original.tick(),stop}); original.issue(stop);
            auto saved=decodeMissionSave(encodeMissionSave(saveSkirmish(cfg,original,journal)));
            auto restoredConfig=skirmishConfig(saved);
            World restored(testCatalog,arena,restoredConfig.setup);
            std::vector<Brain> replayBrains; replayBrains.emplace_back(1,Profile{});
            replaySkirmish(saved,restoredConfig,restored,replayBrains);
            check(original.stateHash()==restored.stateHash() && original.tick()==restored.tick(),"Skirmish hash roundtrip");
            for (int t=0;t<50;++t) {
                for (auto& brain:brains) brain.update(original);
                for (auto& brain:replayBrains) brain.update(restored);
                original.step(); restored.step();
            }
            check(original.stateHash()==restored.stateHash(),"Skirmish AI diverged after resume");
        }

        World splash(testCatalog,arena,ms);
        a=spawn(splash,0,explosiveType,{59,60});
        b=spawn(splash,1,fighterType,{60,60},true);
        int c=spawn(splash,1,fighterType,{62,60},true);
        int outside=spawn(splash,1,fighterType,{66,60},true);
        splash.get(b)->facing=splash.get(c)->facing=3.14159265f;
        splash.issue({Command::Attack,0,{a},{},b}); splash.step();
        check(splash.get(c)->hp<100 && splash.get(c)->hp>splash.get(b)->hp,"Splash must fall off with distance");
        check(splash.get(outside)->hp==100,"Splash hit outside radius");
        check(splash.get(c)->pos.x>62.2f,"Splash did not push target radially outward");
        check(std::any_of(splash.events.begin(),splash.events.end(),[&](const auto& ev) {
            return ev.type==Event::Hit && ev.entity==c && ev.damage>0 && ev.damage<10 && ev.direction.x>.99f;
        }),"Splash victim did not receive its own directional hit event");

        World patrol(testCatalog,arena,ms);
        a=spawn(patrol,0,fighterType,{60,60});
        patrol.issue({Command::Patrol,0,{a},{66,60}});
        advance(patrol,38);
        check(patrol.get(a)->pos.x>65,"Patrol did not reach its destination");
        advance(patrol,42);
        check(patrol.get(a)->pos.x<61,"Patrol did not return to its origin");
        b=spawn(patrol,1,fighterType,{64,60},true);
        advance(patrol,60);
        check(patrol.get(b)->hp<100,"Patrol failed to engage a nearby enemy");
        patrol.destroy(b);
        advance(patrol,100);
        check(patrol.get(a)->order==Order::Patrol && patrol.get(a)->pos.x>=59.5f && patrol.get(a)->pos.x<=66.5f,
              "Patrol did not resume its original route after combat");

        World guard(testCatalog,arena,ms);
        a=spawn(guard,0,fighterType,{60,60});
        b=spawn(guard,1,fighterType,{66,60},true);
        guard.issue({Command::SetStance,0,{a},{},-1,int(Stance::Guard)});
        advance(guard,35);
        check(guard.get(a)->pos.x>62,"Guard did not pursue enemy");
        guard.issue({Command::Move,1,{b},{90,60},-1,-1,true});
        advance(guard,160);
        check(std::abs(guard.get(a)->pos.x-60)<1,"Guard failed to return to its post");
        World stand(testCatalog,arena,ms);
        a=spawn(stand,0,fighterType,{60,60});
        b=spawn(stand,1,fighterType,{66,60},true);
        stand.issue({Command::SetStance,0,{a},{},-1,int(Stance::StandGround)});
        advance(stand,40);
        check(std::abs(stand.get(a)->pos.x-60)<.01f,"Stand Ground abandoned its position");

        World fire(testCatalog,arena,ms);
        int f=fire.placeBuilding(0,structureType,{60,60},true);
        int near=fire.placeBuilding(0,structureType,{63,60},true);
        int far=fire.placeBuilding(0,structureType,{72,60},true);
        fire.get(f)->fire=1;
        advance(fire,60);
        check(fire.get(near)->fire>0 && fire.get(near)->hp<100,"Adjacent structure did not ignite");
        check(fire.get(far)->fire==0,"Fire jumped across empty terrain");
        int site=fire.placeBuilding(0,structureType,{75,60},false);
        check(fire.get(site)->buildingStage==BuildingStage::Construction,"Incomplete building has no construction stage");
        fire.get(far)->hp=40; fire.step();
        check(fire.get(far)->buildingStage==BuildingStage::Damaged,"Damaged building did not change stage");
        fire.destroy(f);
        check(!fire.get(f) && fire.entities()[f].buildingStage==BuildingStage::Destruction,"Destroyed structure still functional or skipped collapse");
        advance(fire,26);
        check(fire.entities()[f].buildingStage==BuildingStage::Ruins && fire.entities()[f].fire>0,"Destroyed structure left no burning ruins");
        advance(fire,170);
        check(fire.entities()[f].buildingStage==BuildingStage::Removed && fire.entities()[f].fire==0,"Ruins did not expire");

        World workers(testCatalog,arena,ms);
        int siteId=workers.placeBuilding(0,structureType,{60,60},false);
        int worker=spawn(workers,0,rules.peasants.at(0),{58.5f,60},true);
        workers.get(worker)->facing=1.57f;
        workers.issue({Command::Repair,0,{worker},{},siteId});
        workers.step();
        check(workers.get(siteId)->progress>0 && workers.get(worker)->anim==Anim::Build &&
              std::cos(workers.get(worker)->facing)>.99f,"Construction did not face the worksite during actual progress");
        workers.get(siteId)->complete=true;
        workers.get(siteId)->hp=50;
        workers.get(worker)->facing=1.57f;
        workers.issue({Command::Repair,0,{worker},{},siteId}); workers.step();
        check(workers.get(siteId)->hp>50 && workers.get(worker)->anim==Anim::Build &&
              std::cos(workers.get(worker)->facing)>.99f,"Repair did not face the building during actual HP recovery");
        workers.get(worker)->carryRice=1000;
        workers.issue({Command::Move,0,{worker},{52,60}});
        workers.step();
        check(workers.get(worker)->anim==Anim::RiceWalk,"Cargo movement did not use rice walk");
        workers.issue({Command::Stop,0,{worker}}); workers.step();
        check(workers.get(worker)->anim==Anim::RiceIdle,"Cargo stop did not use rice idle");
        workers.get(worker)->carryRice=0;
        workers.get(worker)->carryWater=1000;
        workers.issue({Command::Move,0,{worker},{51,60}}); workers.step();
        check(workers.get(worker)->anim==Anim::WaterWalk,"Bucket movement did not use water walk");
        workers.get(worker)->carryWater=0;
        workers.issue({Command::Stop,0,{worker}}); workers.step();
        check(workers.get(worker)->anim==Anim::Idle,"Stopping work retained a stale working clip");

        // A data-driven caster and identical passive targets, independent of installed ability IDs.
        constexpr int casterType=10003, spellId=10004, gearId=10005, summonId=10006, summonGear=10007;
        UnitKind caster=fighter; caster.type=casterType; caster.attacks=false;
        caster.gear={gearId,summonGear};
        testCatalog.units[casterType]=caster;
        GearKind gear; gear.type=gearId; gear.ability=spellId; gear.innate=true;
        testCatalog.gear[gearId]=gear;
        gear.type=summonGear; gear.ability=summonId; testCatalog.gear[summonGear]=gear;
        Ability spell; spell.type=spellId; spell.usage=2; spell.range=4; spell.affectEnemies=true;
        spell.affectUnits=true; spell.disableAttack=true; spell.duration=2; spell.dot=true;
        spell.damage=20; spell.staminaCost=10; spell.charges=1; spell.riceCost=5; spell.yinyangCost=1;
        testCatalog.abilities[spellId]=spell;
        Ability summon; summon.type=summonId; summon.createUnit=fighterType; summon.maxCreated=1; summon.staminaCost=10;
        testCatalog.abilities[summonId]=summon;
        World abilities(testCatalog,arena,ms);
        int casterId=spawn(abilities,0,casterType,{60,60},true);
        int victim=spawn(abilities,1,fighterType,{63,60},true);
        abilities.players()[0].rice=100; abilities.players()[0].points=0;
        auto cast=[&](int ab) {
            abilities.issue({Command::SelectAbility,0,{casterId},{},-1,ab});
            abilities.issue({Command::UseAbility,0,{casterId},{63,60},victim});
        };
        cast(spellId);
        check(abilities.players()[0].rice==100 && abilities.get(casterId)->stamina==caster.stamina,
              "Failed ability spent resources despite missing points");
        abilities.players()[0].points=2;
        cast(spellId);
        check(abilities.get(victim)->hp==100 && !abilities.get(victim)->effects.empty(),
              "Timed damaging spell struck immediately or failed to affect target");
        check(abilities.get(casterId)->effects.empty(),"Enemy-only spell applied its status to its caster");
        abilities.get(victim)->pos={60.8f,60};
        abilities.issue({Command::Attack,1,{victim},{},casterId});
        advance(abilities,10);
        check(abilities.get(victim)->hp<100 && abilities.get(victim)->hp>90,"Periodic spell did not deal damage over time");
        check(abilities.get(casterId)->hp==100,"Disarmed unit could still execute an explicit attack order");
        float riceBefore=abilities.players()[0].rice;
        cast(spellId);
        check(abilities.players()[0].rice==riceBefore,"Reselecting an exhausted ability restored its charge");
        cast(summonId);
        int owned=0; for (const auto& e : abilities.entities()) if (e.alive && e.masterUnit==casterId) ++owned;
        check(owned==1,"Summoning failed to create a living bound unit");
        float staminaBefore=abilities.get(casterId)->stamina;
        cast(summonId);
        check(abilities.get(casterId)->stamina==staminaBefore,"Summon at ownership limit consumed stamina");

        constexpr int aidId=10008, raiseId=10009, aidGear=10010, raiseGear=10011;
        Ability aid; aid.type=aidId; aid.affectAllies=true; aid.affectUnits=true;
        aid.range=4; aid.cleanse=true; aid.healOverTime=true; aid.healthPercent=20; aid.duration=2;
        testCatalog.abilities[aidId]=aid;
        Ability raise=summon; raise.type=raiseId; raise.usage=2; raise.consumeCorpse=true; raise.range=5;
        testCatalog.abilities[raiseId]=raise;
        gear.type=aidGear; gear.ability=aidId; testCatalog.gear[aidGear]=gear;
        gear.type=raiseGear; gear.ability=raiseId; testCatalog.gear[raiseGear]=gear;
        testCatalog.units[casterType].gear={aidGear,raiseGear};
        World support(testCatalog,arena,ms);
        casterId=spawn(support,0,casterType,{60,60},true);
        int ally=spawn(support,0,fighterType,{62,60},true);
        victim=spawn(support,1,fighterType,{64,60},true);
        support.get(ally)->hp=50;
        StatusEffect poison; poison.ability=spellId; poison.dotDps=10; poison.left=4; poison.sourcePlayer=1;
        support.get(ally)->effects.push_back(poison);
        StatusEffect blessing; blessing.ability=999; blessing.damageMult=1.2f; blessing.left=4;
        blessing.sourcePlayer=0;
        support.get(ally)->effects.push_back(blessing);
        support.issue({Command::ToggleAbility,0,{casterId}});
        check(support.get(ally)->hp==50,"Healing over time incorrectly healed instantly");
        check(std::none_of(support.get(ally)->effects.begin(),support.get(ally)->effects.end(),
                         [](const auto& ef){ return ef.dotDps>0; }),"Cleansing failed to remove harmful effect");
        check(std::any_of(support.get(ally)->effects.begin(),support.get(ally)->effects.end(),
                         [](const auto& ef){ return ef.ability==999; }),"Cleansing wrongly removed beneficial effect");
        advance(support,20);
        check(support.get(ally)->hp>59 && support.get(ally)->hp<61,"Healing over time did not restore health at the configured rate");
        support.issue({Command::SelectAbility,0,{casterId},{},-1,raiseId});
        auto raiseCorpse=[&](){ support.issue({Command::UseAbility,0,{casterId},{64,60},victim}); };
        staminaBefore=support.get(casterId)->stamina;
        raiseCorpse();
        check(support.get(casterId)->stamina==staminaBefore,"Corpse-consuming spell succeeded without a corpse");
        support.destroy(victim);
        advance(support,20);
        check(!support.get(victim) && support.entities()[victim].corpseLeft>0,"Dead unit did not leave persistent simulation corpse");
        raiseCorpse();
        check(support.entities()[victim].corpseLeft==0 &&
              std::any_of(support.entities().begin(),support.entities().end(),
                [&](const auto& e){ return e.alive && e.masterUnit==casterId; }),"Corpse was not consumed to create a living unit");

        // Pack 2: independent authored rules, not named commercial-game units.
        constexpr int linkId=10020, theftId=10021, sacrificeId=10022, sweepId=10023, inertType=10024, dockType=10025;
        testCatalog.units[inertType]=fighter; testCatalog.units[inertType].type=inertType; testCatalog.units[inertType].organic=false;
        testCatalog.abilities[raiseId].summonLifetime=3;
        testCatalog.abilities[raiseId].summonRiceUpkeep=2;
        World burial(testCatalog,arena,ms);
        int raiser=spawn(burial,0,casterType,{60,60},true);
        int organic=spawn(burial,1,fighterType,{64,60},true);
        int inorganic=spawn(burial,1,inertType,{65,60},true);
        burial.destroy(organic); burial.destroy(inorganic);
        check(burial.corpses().size()==1 && burial.corpses().front().entity==organic &&
              burial.entities()[inorganic].corpseLeft==0,"Only organic deaths should create ground corpses");
        burial.players()[0].rice=100;
        burial.issue({Command::SelectAbility,0,{raiser},{},-1,raiseId});
        burial.issue({Command::UseAbility,0,{raiser},{64,60},organic});
        int raised=-1;
        for (const auto& e:burial.entities()) if (e.alive && e.masterUnit==raiser) raised=e.id;
        check(raised>=0 && burial.corpses().empty(),"Raise must consume the explicit ground corpse");
        if (raised>=0) {
            burial.issue({Command::SetStance,0,{raised},{},-1,int(Stance::Passive)});
            burial.issue({Command::Move,0,{raised},{70,60},-1,-1,true});
            float at=burial.get(raised)->pos.x;
            advance(burial,20);
            check(burial.get(raised) && burial.get(raised)->pos.x>at+.5f &&
                  burial.players()[0].rice<99.f,"Raised unit must obey orders and pay its owner's upkeep");
            advance(burial,45);
            check(!burial.get(raised) && burial.corpses().empty(),"Expired summon survived or created a recyclable corpse");
        }
        int expired=spawn(burial,1,fighterType,{70,65},true); burial.destroy(expired);
        advance(burial,int((CorpseLifetime+.5f)*TickHz));
        check(burial.corpses().empty() && burial.entities()[expired].corpseLeft==0,"Ground corpse did not expire");

        Ability link; link.type=linkId; link.usage=2; link.affectAllies=true; link.affectUnits=true;
        link.range=5; link.targetRange=8; link.duration=3; link.shareDamage=.5f;
        testCatalog.abilities[linkId]=link;
        Ability theft; theft.type=theftId; theft.usage=2; theft.affectEnemies=true; theft.affectUnits=true;
        theft.range=3; theft.dot=true; theft.damage=20; theft.duration=2; theft.stealRice=12; theft.stealWater=6;
        theft.removeEnemyUpgrade=true; theft.upgradeRefund=.5f;
        constexpr int stolenTech=10027;
        TechniqueKind technology; technology.type=stolenTech; technology.yinyang=4;
        technology.units[0]=fighterType; technology.effects[0]={Tech::Damage,1.2f};
        testCatalog.techniques[stolenTech]=technology;
        testCatalog.abilities[theftId]=theft;
        Ability sacrifice; sacrifice.type=sacrificeId; sacrifice.affectEnemies=true; sacrifice.affectUnits=true;
        sacrifice.range=4; sacrifice.killSelf=true; sacrifice.damage=25; sacrifice.knockback=.8f; sacrifice.damageClassIndex=3;
        testCatalog.abilities[sacrificeId]=sacrifice;
        for (int id:{linkId,theftId,sacrificeId}) {
            GearKind g; g.type=id; g.ability=id; g.innate=true; testCatalog.gear[id]=g;
            testCatalog.units[casterType].gear.push_back(id);
        }
        World bond(testCatalog,arena,ms);
        int source=spawn(bond,0,casterType,{60,60},true);
        int partner=spawn(bond,0,fighterType,{63,60},true);
        int striker=spawn(bond,1,fighterType,{59,60});
        bond.get(source)->facing=3.14159265f;
        bond.issue({Command::SelectAbility,0,{source},{},-1,linkId});
        bond.issue({Command::UseAbility,0,{source},{63,60},partner});
        bond.issue({Command::Attack,1,{striker},{},source}); bond.step();
        check(std::abs(bond.get(source)->hp-95)<.05f && std::abs(bond.get(partner)->hp-95)<.05f,
              "Damage link did not split actual incoming damage without recursion");
        check(std::any_of(bond.events.begin(),bond.events.end(),[](auto& ev){return ev.type==Event::Link;}),
              "Link missing feedback event");
        bond.issue({Command::Stop,1,{striker}}); bond.issue({Command::SetStance,1,{striker},{},-1,int(Stance::Passive)});
        advance(bond,65);
        check(bond.get(source)->effects.empty(),"Damage link failed to expire");

        World drain(testCatalog,arena,ms);
        source=spawn(drain,0,casterType,{60,60},true);
        int enemy=spawn(drain,1,fighterType,{63,60},true);
        int enemy2=spawn(drain,1,fighterType,{64,60},true);
        drain.players()[0].rice=50; drain.players()[0].water=50;
        drain.players()[0].points=0;
        drain.players()[1].rice=80; drain.players()[1].water=80;
        drain.players()[1].techniques.insert(stolenTech);
        check(drain.researchedWeapon(*drain.get(enemy),fighter.melee).damage>fighter.melee.damage,
              "Theft fixture has no researched weapon damage to remove");
        drain.issue({Command::SelectAbility,0,{source},{},-1,theftId});
        drain.issue({Command::UseAbility,0,{source},{63,60},enemy});
        check(drain.players()[0].rice==62 && drain.players()[1].rice==68 &&
              drain.players()[0].water==56 && drain.players()[1].water==74,
              "Resource theft must transfer once per hostile owner and conserve totals");
        check(!drain.players()[1].techniques.contains(stolenTech) &&
              drain.researchedWeapon(*drain.get(enemy),fighter.melee).damage==fighter.melee.damage && drain.players()[0].points==2,
              "Removed upgrade did not revert its bonus and return the configured point fraction");
        advance(drain,20);
        check(drain.get(enemy)->hp<100 && drain.get(enemy2)->hp<100,"Poison did not tick on both valid targets");

        World burst(testCatalog,arena,ms);
        source=spawn(burst,0,casterType,{60,60},true);
        enemy=spawn(burst,1,fighterType,{62,60},true);
        partner=spawn(burst,0,fighterType,{60,62},true);
        int distant=spawn(burst,1,fighterType,{66,60},true);
        burst.issue({Command::SelectAbility,0,{source},{},-1,sacrificeId});
        burst.issue({Command::ToggleAbility,0,{source}});
        check(!burst.get(source) && burst.get(enemy)->hp<100 && burst.get(enemy)->pos.x>62.4f &&
              burst.get(partner)->hp==100 && burst.get(distant)->hp==100,
              "Sacrifice did not consume caster, damage and knock back only nearby enemies");
        check(std::any_of(burst.events.begin(),burst.events.end(),[](auto& ev){return ev.type==Event::Sacrifice;}),
              "Sacrifice missing class-specific feedback");

        Ability sweep; sweep.type=sweepId; sweep.usage=2; sweep.range=2.5f; sweep.targetRange=20;
        sweep.damage=20; sweep.fire=0.3f; sweep.knockback=.8f; sweep.damageClassIndex=3;
        sweep.affectEnemies=sweep.affectUnits=sweep.affectBuildings=true; sweep.yinyangCost=2;
        testCatalog.abilities[sweepId]=sweep;
        BuildingKind dock=structure; dock.type=dockType; dock.dockUnit=fighterType; dock.dockCount=2; dock.dockAbility=sweepId; dock.dockTime=.2f;
        testCatalog.buildings[dockType]=dock;
        World monument(testCatalog,arena,ms);
        int dockId=monument.placeBuilding(0,dockType,{60,60},true);
        int d1=spawn(monument,0,fighterType,{57,60},true), d2=spawn(monument,0,fighterType,{57,61},true);
        enemy=spawn(monument,1,fighterType,{65,60},true);
        enemy2=spawn(monument,1,fighterType,{70,60},true);
        distant=spawn(monument,1,fighterType,{67,66},true);
        int flammable=monument.placeBuilding(1,structureType,{70,62},true);
        monument.players()[0].points=1;
        monument.issue({Command::Enter,0,{d1,d2},{},dockId}); advance(monument,50);
        check(monument.get(dockId)->garrison.size()==2 && monument.sweeps().empty(),
              "Docking failed to retain the required two units until a valid cast");
        monument.issue({Command::UseAbility,0,{}, {74,60},dockId,sweepId}); monument.step();
        check(monument.sweeps().empty() && monument.players()[0].points==1,"Unaffordable dock cast fired");
        monument.players()[0].points=2;
        monument.issue({Command::UseAbility,0,{}, {74,60},dockId,sweepId}); monument.step();
        check(monument.sweeps().size()==1 && monument.players()[0].points==0 &&
              !monument.get(d1)->hidden && !monument.get(d2)->hidden,"Dock cast did not create a sweep and release docked units");
        advance(monument,60);
        check(monument.get(enemy) && monument.get(enemy2) && monument.get(distant) && monument.get(flammable) &&
              monument.get(enemy)->hp<100 && monument.get(enemy2)->hp<100 &&
              monument.get(enemy)->hp>=79.99f && monument.get(distant)->hp==100 &&
              monument.get(flammable)->fire>0,"Sweep did not travel, hit once, spare off-path enemies and ignite structures");
        check(monument.sweeps().empty(),"Sweep did not expire");

        constexpr int healerType=10026;
        auto healer=caster; healer.type=healerType; healer.healer=true; testCatalog.units[healerType]=healer;
        World medic(testCatalog,arena,ms);
        int medicId=spawn(medic,0,healerType,{60,60},true);
        partner=spawn(medic,0,fighterType,{63,60},true);
        medic.get(partner)->hp=70;
        medic.get(partner)->effects={poison,blessing};
        advance(medic,12);
        check(medic.get(partner)->hp>80 && std::none_of(medic.get(partner)->effects.begin(),medic.get(partner)->effects.end(),
              [](auto& ef){return ef.dotDps>0;}) &&
              std::any_of(medic.get(partner)->effects.begin(),medic.get(partner)->effects.end(),
              [](auto& ef){return ef.ability==999;}) && medic.get(medicId)->stamina<healer.stamina,
              "Passive healer did not cleanse harmful effects while retaining buffs");

        std::cout<<"generic_pack2_behavior_checked\n";

        // Pack 3: independently authored companion, status and production rules.
        {
        constexpr int workerType=10100, denType=10101, companionType=10102, masterType=10103;
        constexpr int purchase=10104, contagionId=10105, feralId=10106, armorId=10107, blessingId=10108;
        constexpr int zoneCast=10109, zoneType=10110, zonePayload=10111;
        constexpr int howlId=10112, poisonCast=10113, poisonField=10114;
        auto worker=fighter; worker.type=workerType; worker.peasant=true; worker.attacks=false;
        testCatalog.units[workerType]=worker;
        auto companion=fighter; companion.type=companionType; companion.rice=5; companion.water=2;
        testCatalog.units[companionType]=companion; testCatalog.wolfType=companionType;
        auto master=fighter; master.type=masterType; master.numOwnedWolves=2; master.companionBonus=.2f;
        testCatalog.units[masterType]=master;
        auto den=structure; den.type=denType; den.wolvesDen=true; den.companionTime=.2f;
        testCatalog.buildings[denType]=den;
        GearKind sacrificeGear; sacrificeGear.type=purchase; sacrificeGear.building=structureType;
        sacrificeGear.eatPeasant=true; sacrificeGear.rice=5; sacrificeGear.seconds=.2f;
        testCatalog.gear[purchase]=sacrificeGear;
        World forge(testCatalog,arena,ms);
        int forgeId=forge.placeBuilding(0,structureType,{60,60},true);
        forge.players()[0].rice=100;
        // Move starting workers away from the sacrifice site.
        for (auto& e:forge.entities()) if (e.owner==0 && e.kind==Kind::Unit && testCatalog.unit(e.type).peasant)
            e.pos={100,100};
        forge.issue({Command::BuyGear,0,{}, {},forgeId,purchase}); advance(forge,8);
        check(!forge.players()[0].gear.contains(purchase) && forge.players()[0].rice==100,
              "Sacrifice gear accepted without a nearby idle worker");
        int offering=spawn(forge,0,workerType,{62,60},true);
        int spared=spawn(forge,0,workerType,{65,60},true);
        forge.issue({Command::BuyGear,0,{}, {},forgeId,purchase}); advance(forge,8);
        check(!forge.get(offering) && forge.get(spared) && forge.players()[0].gear.contains(purchase) &&
              forge.players()[0].rice==95,"Sacrifice gear failed to consume one worker and grant paid gear");
        check(std::any_of(forge.events.begin(),forge.events.end(),[](auto& e){return e.type==Event::GearSacrifice;}),
              "Worker sacrifice feedback missing");

        Ability disease; disease.type=contagionId; disease.usage=2; disease.range=2;
        disease.affectEnemies=disease.affectUnits=disease.dot=true; disease.damage=40; disease.duration=4;
        disease.armorDelta[0]=.5f; disease.contagionRadius=4; disease.contagionInterval=.25f;
        Ability feral; feral.type=feralId; feral.feral=true; feral.duration=3;
        feral.moveMult=1.5f; feral.damageMult=2.f; feral.regenPerSecond=10; feral.knockback=.6f;
        Ability shell; shell.type=armorId; shell.duration=3; shell.reactiveArmor=.5f; shell.reactiveDuration=2.f;
        Ability bless; bless.type=blessingId; bless.duration=2; bless.affectAllies=bless.affectUnits=true;
        bless.range=4; bless.damageMult=1.5f; bless.healthPercent=20;
        Ability payload; payload.type=zonePayload; payload.affectAllies=payload.affectUnits=true;
        payload.healthPercent=10; payload.damageMult=1.25f; payload.duration=1;
        Ability field; field.type=zoneCast; field.usage=2; field.createMagic=zoneType; field.targetRange=20; field.staminaCost=5;
        Ability howl; howl.type=howlId; howl.companionHowl=true; howl.duration=3; howl.damageMult=1.4f;
        Ability poisonZone=field; poisonZone.type=poisonCast; poisonZone.createMagic=poisonField;
        for (const auto& a:{disease,feral,shell,bless,field,payload,howl,poisonZone}) {
            testCatalog.abilities[a.type]=a;
            GearKind g; g.type=a.type; g.ability=a.type; g.innate=true; testCatalog.gear[g.type]=g;
            testCatalog.units[casterType].gear.push_back(g.type);
        }
        testCatalog.units[masterType].gear={howlId};
        MagicKind fieldKind; fieldKind.type=zoneType; fieldKind.abilities={zonePayload,-1};
        fieldKind.radius=3; fieldKind.duration=2; fieldKind.maxPerPlayer=1;
        testCatalog.magicObjects[zoneType]=fieldKind;
        fieldKind.type=poisonField; fieldKind.abilities={contagionId,-1}; testCatalog.magicObjects[poisonField]=fieldKind;
        auto cast=[&](World& world,int id,int ab,Vec2 point={}) {
            world.issue({Command::SelectAbility,0,{id},{},-1,ab});
            world.issue({Command::UseAbility,0,{id},point,-1});
        };
        World outbreak(testCatalog,arena,ms);
        int mage=spawn(outbreak,0,casterType,{55,60},true);
        int infected=spawn(outbreak,1,fighterType,{60,60},true);
        int contact=spawn(outbreak,1,fighterType,{63.5f,60},true);
        int remote=spawn(outbreak,1,fighterType,{72,60},true);
        int friendly=spawn(outbreak,0,fighterType,{62,61},true);
        cast(outbreak,mage,contagionId,{60,60}); advance(outbreak,20);
        auto susceptible=outbreak.get(contact);
        Weapon blunt=fighter.melee; blunt.damageClass=0;
        check(outbreak.get(infected)->hp<100 && susceptible && susceptible->hp<100 &&
              outbreak.get(remote)->hp==100 && outbreak.get(friendly)->hp==100 &&
              std::any_of(susceptible->effects.begin(),susceptible->effects.end(),[&](auto& e){return e.ability==contagionId && e.armorDelta[0]>.4f;}),
              "Contagion failed to spread damage and armor shred only to nearby hostile units");
        check(susceptible && outbreak.multiplier(*outbreak.get(mage),*susceptible,blunt)>=1.5f,
              "Contagion armor shred was not used in combat damage");
        check(std::any_of(outbreak.events.begin(),outbreak.events.end(),[](auto& e){return e.type==Event::Contagion;}),
              "Contagion feedback missing");
        advance(outbreak,80);
        check(outbreak.get(contact) && outbreak.get(contact)->effects.empty(),"Contagion did not expire");

        World pack(testCatalog,arena,ms);
        int denId=pack.placeBuilding(0,denType,{60,60},true);
        int leader=spawn(pack,0,masterType,{63,60},true);
        pack.players()[0].rice=100; pack.players()[0].water=100;
        advance(pack,20);
        std::vector<int> wolves;
        for (const auto& e:pack.entities()) if (e.alive && e.type==companionType && e.masterUnit==leader) wolves.push_back(e.id);
        check(wolves.size()==2 && pack.players()[0].rice==90 && pack.players()[0].water==96,
              "Companion production failed to respect ownership cap and costs");
        if (wolves.size()==2) {
            cast(pack,leader,howlId);
            check(std::all_of(wolves.begin(),wolves.end(),[&](int id){return std::any_of(
                pack.get(id)->effects.begin(),pack.get(id)->effects.end(),[&](auto& e){return e.ability==howlId && e.damageMult>1.3f;});}),
                "Master howl did not buff its nearby bound companions");
            float original=pack.get(wolves[0])->pos.x;
            pack.issue({Command::Move,0,{leader},{74,60},-1,-1,true}); advance(pack,100);
            check(pack.get(wolves[0]) && pack.get(wolves[0])->pos.x>original+4 &&
                  pack.get(wolves[0])->masterUnit==leader,"Bound companion failed to follow its moving master");
            int victim=spawn(pack,1,fighterType,{78,60},true);
            pack.get(victim)->hp=pack.get(victim)->maxHp=500;
            pack.issue({Command::Attack,0,{leader},{},victim}); advance(pack,100);
            check(pack.get(victim) && pack.get(victim)->hp<470 &&
                  std::any_of(pack.events.begin(),pack.events.end(),[&](auto& e){return e.type==Event::Attack && std::find(wolves.begin(),wolves.end(),e.entity)!=wolves.end();}),
                  "Companions failed to assist their master's attack");
            auto* enemyView=pack.get(victim);
            if (enemyView) check(pack.multiplier(*pack.get(leader),*enemyView,fighter.melee)>1.2f,
                                 "Nearby companions did not boost their master's combat multiplier");
            pack.destroy(leader); pack.step();
            check(pack.get(wolves[0]) && pack.get(wolves[0])->masterUnit<0,"Companion ownership was not released on master death");
        }
        check(pack.get(denId)!=nullptr,"Companion production damaged its own den");

        testCatalog.units[casterType].attacks=true;
        World rage(testCatalog,arena,ms);
        mage=spawn(rage,0,casterType,{60,60},true);
        int dummy=spawn(rage,1,fighterType,{61,60},true);
        rage.get(mage)->hp=60; rage.get(dummy)->facing=3.14159265f;
        cast(rage,mage,feralId);
        rage.issue({Command::Attack,0,{mage},{},dummy}); advance(rage,10);
        check(rage.get(mage)->hp>63 && rage.get(dummy)->hp<85 && rage.get(dummy)->pos.x>61.5f &&
              std::any_of(rage.get(mage)->effects.begin(),rage.get(mage)->effects.end(),[](auto& e){return e.feral;}),
              "Feral state did not provide timed damage, regeneration and impact knockback");
        rage.issue({Command::Stop,0,{mage}}); advance(rage,65);
        check(std::none_of(rage.get(mage)->effects.begin(),rage.get(mage)->effects.end(),[](auto& e){return e.feral;}),
              "Feral state failed to expire");
        World sprint(testCatalog,arena,ms);
        int runner=spawn(sprint,0,casterType,{60,60},true), control=spawn(sprint,0,casterType,{60,65},true);
        cast(sprint,runner,feralId);
        sprint.issue({Command::Move,0,{runner},{80,60},-1,-1,true});
        sprint.issue({Command::Move,0,{control},{80,65},-1,-1,true});
        advance(sprint,20);
        check(sprint.get(runner)->pos.x>sprint.get(control)->pos.x+.7f,"Feral speed modifier did not affect real movement");

        World ward(testCatalog,arena,ms);
        mage=spawn(ward,0,casterType,{60,60},true); int foe=spawn(ward,1,fighterType,{59,60});
        ward.get(mage)->facing=3.14159265f;
        cast(ward,mage,armorId);
        ward.issue({Command::Attack,1,{foe},{},mage}); ward.step();
        float hp1=ward.get(mage)->hp;
        ward.get(foe)->cooldown=0; ward.step();
        check(std::abs(hp1-90)<.1f && std::abs(ward.get(mage)->hp-85)<.1f &&
              std::any_of(ward.events.begin(),ward.events.end(),[](auto& e){return e.type==Event::Armor;}),
              "Reactive armor failed to reduce the subsequent hit");
        ward.issue({Command::Stop,1,{foe}});
        ward.issue({Command::SetStance,1,{foe},{},-1,int(Stance::Passive)});
        advance(ward,65);
        float before=ward.get(mage)->hp;
        ward.issue({Command::Attack,1,{foe},{},mage}); ward.get(foe)->cooldown=0; ward.step();
        check(std::abs(before-ward.get(mage)->hp-10)<.1f && ward.get(mage)->effects.empty(),"Reactive armor survived its duration");

        World shrine(testCatalog,arena,ms);
        mage=spawn(shrine,0,casterType,{60,60},true);
        int ally=spawn(shrine,0,fighterType,{62,60},true);
        int hostile=spawn(shrine,1,fighterType,{63,60},true);
        shrine.get(ally)->hp=50; shrine.get(hostile)->hp=50;
        cast(shrine,mage,blessingId);
        check(shrine.get(ally)->hp==70 && shrine.get(hostile)->hp==50 &&
              std::any_of(shrine.get(ally)->effects.begin(),shrine.get(ally)->effects.end(),[](auto& e){return e.damageMult>1;}),
              "Area blessing did not heal and buff allies only");
        cast(shrine,mage,zoneCast,{62,60}); advance(shrine,23);
        check(shrine.zones().size()==1 && shrine.zones()[0].style==ZoneStyle::Blessing &&
              shrine.get(ally)->hp>70 && shrine.get(hostile)->hp==50,
              "Magic object payload did not pulse allied healing with a distinct zone class");
        float stamina=shrine.get(mage)->stamina;
        cast(shrine,mage,zoneCast,{62,60});
        check(shrine.zones().size()==1 && shrine.get(mage)->stamina==stamina,"Zone ownership cap charged for a rejected cast");
        advance(shrine,40); check(shrine.zones().empty(),"Magic object did not expire");
        float allyHp=shrine.get(ally)->hp;
        cast(shrine,mage,poisonCast,{63,60}); advance(shrine,20);
        check(shrine.zones().size()==1 && shrine.zones()[0].style==ZoneStyle::Poison &&
              shrine.get(hostile)->hp<50 && shrine.get(ally)->hp==allyHp,"Hostile DoT zone failed distinct classification and target filtering");
        std::cout<<"generic_pack3_behavior_checked\n";
        }

        // Pack 4: behavioral tests for independently authored economy and mounts.
        {
        constexpr int farmerType=10200, horseType=10201, wildType=10202, riderType=10203, stableType=10204, fieldType=10205, towerType=10206, techId=10207;
        auto farmer=fighter; farmer.type=farmerType; farmer.peasant=true; farmer.attacks=false;
        auto horse=fighter; horse.type=horseType; horse.hp=90; horse.attacks=false;
        auto wild=horse; wild.type=wildType;
        auto rider=fighter; rider.type=riderType; rider.mountType=horseType; rider.run=6; rider.walk=3; rider.stamina=100;
        auto stable=structure; stable.type=stableType; stable.stables=true; stable.clan=0;
        auto field=structure; field.type=fieldType; field.riceField=true;
        auto tower=structure; tower.type=towerType; tower.watchtower=true; tower.clan=0;
        rider.canEnterWatchtower=true;
        Catalog eco=testCatalog;
        eco.units[farmerType]=farmer; eco.units[horseType]=horse; eco.units[wildType]=wild; eco.units[riderType]=rider;
        eco.horseTrainedType=horseType; eco.horseWildType=wildType;
        eco.buildings[stableType]=stable; eco.buildings[fieldType]=field; eco.buildings[towerType]=tower;
        Map farmMap=arena; farmMap.rice.push_back({{60,60,0},{60,61,0},0});
        {
            // Use real hut production rather than editing a worker order by hand.
            auto only=ms; only.scripted=true;
            int hutType=-1;
            for (const auto& [id,k]:eco.buildings) if (k.hut && k.clan==0) { hutType=id; break; }
            require(hutType>=0,"Missing production fixture hut");
            World rally(eco,farmMap,only);
            int hut=rally.placeBuilding(0,hutType,{48,60},true);
            auto setRally=Command::SetRally;
            rally.issue({setRally,0,{}, {53,67},hut});
            rally.players()[0].spawnLeft=0; rally.step();
            int moved=-1; for (const auto& e:rally.entities()) if (e.kind==Kind::Unit && e.owner==0) moved=e.id;
            check(moved>=0 && rally.get(moved)->order==Order::Move && std::hypot(rally.get(moved)->goal.x-53,rally.get(moved)->goal.y-67)<2,
                  "Hut terrain rally did not move produced worker");
            rally.issue({setRally,0,{}, {60,60},hut,int(Resource::Rice)});
            rally.players()[0].spawnLeft=0; rally.step();
            int gather=-1; for (const auto& e:rally.entities()) if (e.kind==Kind::Unit && e.owner==0 && e.id!=moved) gather=e.id;
            check(gather>=0 && rally.get(gather)->order==Order::Gather && rally.get(gather)->job==Resource::Rice,
                  "Hut resource rally did not assign gathering");
            bool harvested=false;
            for (int t=0;t<90*TickHz;++t) {
                rally.step();
                for (const auto& event:rally.events) if (event.type==Event::Harvest && event.entity==gather) harvested=true;
                rally.events.clear();
                if (harvested) break;
            }
            check(harvested && rally.rice()[0].lastHarvest>0,"Rallied worker did not harvest actual crop");
        }
        World farm(eco,farmMap,ms);
        int worker=spawn(farm,0,farmerType,{60,61},true);
        farm.issue({Command::Gather,0,{worker},{},0,int(Resource::Rice)});
        int harvested=0;
        for (int i=0;i<100*TickHz;++i) {
            farm.step(); harvested+=farm.get(worker)->carryRice; farm.get(worker)->carryRice=0;
        }
        check(harvested>0 && harvested<80000,"A single crop did not deplete under sustained harvesting");
        check(harvested+farm.rice()[0].stock<=eco.cropCapacity+eco.cropGrowPerTick*100*TickHz,"Crop stock conservation failed");
        farm.issue({Command::Stop,0,{worker}});
        int stock=farm.rice()[0].stock;
        advance(farm,20*TickHz);
        check(farm.rice()[0].stock>stock && farm.rice()[0].stock<=farm.rice()[0].capacity,"Depleted crop did not regrow in bounds");
        {
            World interrupted(eco,farmMap,ms);
            const int farmer=spawn(interrupted,0,farmerType,{60,61},true);
            int building=interrupted.placeBuilding(0,fieldType,{66,60},true);
            interrupted.issue({Command::Gather,0,{farmer},{},0,int(Resource::Rice)});
            interrupted.issue({Command::Repair,0,{farmer},{},building});
            bool resumed=false;
            for (int t=0;t<15*TickHz && !resumed;++t) {
                interrupted.step();
                resumed=std::any_of(interrupted.events.begin(),interrupted.events.end(),[&](const auto& event) {
                    return event.type==Event::Harvest && event.entity==farmer && event.value==1;
                });
                interrupted.events.clear();
            }
            check(resumed,"Worker did not resume rice after a repair order finished");
            interrupted.issue({Command::Stop,0,{farmer}});
            advance(interrupted,TickHz);
            check(interrupted.get(farmer)->order==Order::Idle,"Stop restarted the worker's previous job");
        }
        World dry(eco,farmMap,ms), wet(eco,farmMap,ms);
        int dryWorker=spawn(dry,0,farmerType,{60,61},true), wetWorker=spawn(wet,0,farmerType,{60,61},true);
        for (auto [world,id]:std::vector<std::pair<World*,int>>{{&dry,dryWorker},{&wet,wetWorker}}) {
            world->issue({Command::Gather,0,{id},{},0,int(Resource::Rice)});
            for (int t=0;t<30*TickHz;++t) {world->step(); world->get(id)->carryRice=0;}
            world->issue({Command::Stop,0,{id}});
        }
        wet.get(wetWorker)->carryWater=3000;
        wet.issue({Command::WaterRice,0,{wetWorker},{60,60},0}); advance(wet,22);
        wet.issue({Command::Stop,0,{wetWorker}}); advance(dry,22);
        check(wet.rice()[0].wateredUntil>wet.seconds(),"Worker failed to irrigate crop");
        advance(dry,20*TickHz); advance(wet,20*TickHz);
        check(wet.rice()[0].stock>dry.rice()[0].stock,"Watered crop did not regrow faster");
        int fieldId=farm.placeBuilding(0,fieldType,{75,60},true);
        size_t nodes=farm.rice().size(); farm.destroy(fieldId);
        check(farm.rice().size()==nodes,"Field destruction invalidated stable crop indices");

        World cavalry(eco,arena,ms);
        int mount=spawn(cavalry,0,horseType,{60,60},true);
        int mounted=spawn(cavalry,0,riderType,{61,60},true);
        cavalry.get(mount)->hp=45;
        cavalry.issue({Command::MountHorse,0,{mounted},{},mount}); advance(cavalry,5);
        check(cavalry.get(mounted)->mounted && !cavalry.get(mount) && std::abs(cavalry.get(mounted)->horseHp-45)<.01f,
              "Mounting did not preserve the horse's health");
        cavalry.issue({Command::Dismount,0,{mounted}});
        bool preserved=false;
        for (const auto& e:cavalry.entities()) if (e.alive && e.owner==0 && e.type==horseType && std::abs(e.hp-45)<.01f) preserved=true;
        check(!cavalry.get(mounted)->mounted && preserved,"Dismount failed to return one horse with conserved HP");
        int enemyStable=cavalry.placeBuilding(1,stableType,{66,60},true);
        cavalry.get(enemyStable)->storedHorses=1;
        cavalry.issue({Command::MountHorse,0,{mounted},{},enemyStable});
        advance(cavalry,100);
        check(!cavalry.get(mounted)->mounted && cavalry.get(enemyStable)->storedHorses==1,"Enemy stable allowed mount theft");

        World charge(eco,arena,ms);
        int charger=spawn(charge,0,riderType,{50,60},true);
        int victim=spawn(charge,1,fighterType,{62,60},true);
        int bystander=spawn(charge,1,fighterType,{57,60.8f},true);
        charge.get(charger)->mounted=true; charge.get(charger)->horseHp=90;
        charge.get(victim)->facing=3.14159265f;
        charge.issue({Command::SetRun,0,{charger},{},-1,-1,false,true});
        charge.issue({Command::Attack,0,{charger},{},victim});
        for (int t=0;t<240 && charge.get(victim)->hp==100;++t) charge.step();
        check(charge.get(victim)->hp<87,"Running cavalry did not earn a charge damage bonus");
        check(charge.get(bystander)->hp<100,"Mounted charge failed to trample a nearby hostile unit");
        check(std::any_of(charge.events.begin(),charge.events.end(),[](const auto& e){return e.type==Event::Charge;}) &&
              std::any_of(charge.events.begin(),charge.events.end(),[](const auto& e){return e.type==Event::Trample;}),"Cavalry feedback events missing");

        World escort(eco,arena,ms);
        int st=escort.placeBuilding(0,stableType,{62,62},true);
        int handler=spawn(escort,0,farmerType,{45,45},true);
        int wildHorse=spawn(escort,-1,wildType,{46,45});
        escort.issue({Command::TameHorse,0,{handler},{},wildHorse}); advance(escort,60);
        check(escort.get(st)->storedHorses==0 && escort.get(wildHorse),"Tamed horse teleported into distant storage");
        advance(escort,600);
        check(escort.get(st)->storedHorses==1 && !escort.get(wildHorse),"Horse escort failed to reach friendly storage");

        TechniqueKind tech; tech.type=techId; tech.clan=0; tech.building=stableType; tech.rice=1; tech.seconds=.2f;
        tech.units[0]=riderType; tech.effects[0]={Tech::Damage,1.1f};
        eco.techniques[techId]=tech; eco.buildings[stableType].techniques.push_back(techId);
        // This planner fixture has ranged-capable riders, independent of
        // the melee cavalry fixtures exercised earlier in this block.
        eco.units[riderType].missile=rider.melee; eco.units[riderType].missile.maxRange=7;
        World planner(eco,arena,ms);
        int aiStable=planner.placeBuilding(0,stableType,{60,60},true);
        int aiTower=planner.placeBuilding(0,towerType,{66,60},true);
        planner.get(aiStable)->storedHorses=1;
        int scout=spawn(planner,0,riderType,{62,60},true);
        int guard=spawn(planner,0,riderType,{65,60},true);
        planner.players()[0].rice=500; planner.players()[0].water=500;
        Profile profile; profile.horses=100; profile.intelligence=100; profile.cleverness=100; profile.gearUsage=100;
        Brain brain(0,profile,Difficulty::Hard);
        brain.update(planner);
        check(planner.get(aiStable)->techResearch==techId,"Tactical AI did not start affordable technique research");
        check(planner.get(scout)->order==Order::MountHorse || planner.get(guard)->order==Order::MountHorse,"Tactical AI did not use a stored mount");
        check(planner.get(scout)->order==Order::Garrison || planner.get(guard)->order==Order::Garrison,"Tactical AI did not garrison a tower");

        // Exercise the actual local weapon bindings; a nearer melee-only unit
        // must not displace a farther ranged candidate in any AI difficulty.
        auto melee=std::find_if(eco.units.begin(),eco.units.end(),[](const auto& entry) {
            return canonical(entry.second.name)=="dragon spearman";
        });
        auto ranged=std::find_if(eco.units.begin(),eco.units.end(),[](const auto& entry) {
            return canonical(entry.second.name)=="serpent crossbowman";
        });
        require(melee!=eco.units.end() && ranged!=eco.units.end(),"Missing real garrison weapon fixtures");
        const int meleeType=melee->first, rangedType=ranged->first;
        require(melee->second.canEnterWatchtower && melee->second.melee.valid() && !melee->second.missile.valid() &&
                ranged->second.canEnterWatchtower && ranged->second.missile.valid(),"Unexpected garrison weapon bindings");
        MatchSetup towerSetup=ms; towerSetup.scripted=true; towerSetup.fogOfWar=true;
        eco.buildings[towerType].los=8;
        for (auto difficulty:{Difficulty::Easy,Difficulty::Normal,Difficulty::Hard}) {
            World selection(eco,arena,towerSetup);
            int watch=selection.placeBuilding(0,towerType,{60,60},true);
            int nearMelee=spawn(selection,0,meleeType,{58,60},true);
            int farRanged=spawn(selection,0,rangedType,{54,60},true);
            Profile defensive; defensive.cleverness=100; defensive.horses=0;
            Brain defender(0,defensive,difficulty); defender.update(selection);
            check(selection.get(nearMelee)->order!=Order::Garrison &&
                  selection.get(farRanged)->order==Order::Garrison && selection.get(farRanged)->target==watch,
                  "Tactical AI chose melee-only Spearman over ranged tower candidate");
        }
        World lookout(eco,arena,towerSetup);
        int watch=lookout.placeBuilding(0,towerType,{60,60},true);
        int guardId=spawn(lookout,0,meleeType,{58,60},true);
        int target=spawn(lookout,1,fighterType,{64,60},true);
        const float targetHp=lookout.get(target)->hp;
        lookout.issue({Command::Garrison,0,{guardId},{},watch});
        bool meleeShot=false;
        for (int i=0;i<4*TickHz;++i) {
            lookout.step();
            meleeShot|=std::any_of(lookout.projectiles().begin(),lookout.projectiles().end(),[&](const auto& p){return p.source==guardId;});
        }
        check(lookout.get(guardId)->hidden && lookout.get(guardId)->garrisonedIn==watch &&
              lookout.get(watch)->garrison.size()==1,"Manual melee lookout could not garrison");
        check(!meleeShot && lookout.get(target)->hp==targetHp &&
              std::none_of(lookout.events.begin(),lookout.events.end(),[&](const auto& e){return e.type==Event::Attack && e.entity==guardId;}),
              "Manually garrisoned melee-only Spearman fired a projectile");
        check(lookout.visible(0,{72,60}),"Melee lookout lost the tower line-of-sight bonus");
        lookout.get(watch)->towerCharge=1;
        lookout.issue({Command::TowerPower,0,{},lookout.get(target)->pos,watch});
        check(lookout.get(watch)->towerCharge==0 &&
              std::any_of(lookout.get(target)->effects.begin(),lookout.get(target)->effects.end(),[](const auto& e){return e.stunned;}),
              "Melee lookout lost tower power");
        int shooter=spawn(lookout,0,rangedType,{58,60},true);
        lookout.issue({Command::Garrison,0,{shooter},{},watch});
        bool missileShot=false;
        for (int i=0;i<4*TickHz;++i) {
            lookout.step();
            missileShot|=std::any_of(lookout.projectiles().begin(),lookout.projectiles().end(),[&](const auto& p){
                return p.source==shooter && p.weapon.type==ranged->second.missile.type && p.from.z>lookout.get(watch)->z+4;
            });
        }
        check(missileShot && lookout.get(shooter)->garrisonedIn==watch,"Ranged tower occupant did not launch an elevated missile");
        std::cout<<"watchtower_ranged_only_checked\n";
        std::cout<<"generic_pack4_behavior_checked\n";
        }

        // Recipe-specific call-in must select the nearest idle, eligible input.
        rules.training[structureType]={{fighterType,explosiveType,1,3},{casterType,fighterType,1,3}};
        testCatalog.units[explosiveType].rice=10; testCatalog.units[explosiveType].water=5;
        World school(testCatalog,arena,ms);
        int schoolId=school.placeBuilding(0,structureType,{60,60},true);
        int wrong=spawn(school,0,casterType,{62,60},true);
        int busy=spawn(school,0,fighterType,{63,60},true);
        int nearest=spawn(school,0,fighterType,{64,60},true);
        int next=spawn(school,0,fighterType,{66,60},true);
        school.issue({Command::Move,0,{busy},{80,60}});
        school.players()[0].rice=0; school.players()[0].water=0;
        auto call=[&](){ school.issue({Command::CallPeasant,0,{}, {},schoolId,explosiveType}); };
        call();
        check(school.get(wrong)->order==Order::Idle && school.get(nearest)->order==Order::Idle,
              "Unaffordable recipe called a unit");
        school.players()[0].rice=100; school.players()[0].water=100;
        call();
        check(school.get(nearest)->order==Order::Enter && school.get(wrong)->order==Order::Idle &&
              school.get(busy)->order==Order::Move && school.get(next)->order==Order::Idle,
              "Training recipe did not choose the nearest idle eligible input");
        call();
        check(school.get(next)->order==Order::Enter,"Second call did not send the next eligible input");
        bool sawQueue=false;
        for (int i=0;i<240;++i) {
            school.step();
            const auto* building=school.get(schoolId);
            sawQueue=sawQueue || (building->training>=0 && !building->queue.empty());
        }
        check(sawQueue && school.get(nearest)->type==explosiveType && school.get(next)->type==explosiveType,
              "Training queue did not advance both called units through the requested recipe");
        rules.training.erase(structureType);
    }

    // Independent scripted mission, with no skirmish starting town or army.
    {
        Map map; map.width=map.height=65; map.tiles.resize(65*65); map.composition.fill(int8_t(Ground::Grass));
        Catalog missionCat=catalog;
        UnitKind scout; scout.type=11000; scout.attacks=false; scout.hp=100; scout.walk=5; scout.ground.fill(1);
        missionCat.units[scout.type]=scout;
        BuildingKind depot; depot.type=11001; depot.lo={-1,-1}; depot.hi={1,1};
        missionCat.buildings[depot.type]=depot;
        MatchSetup setup; setup.players={{0,false},{3,false}}; setup.scripted=true; setup.spawnWildlife=false;
        const auto scripts=parseMissionScripts(R"MISSION(
mission fixture "Beacon exercise" "synthetic" 0 3 42
brief "Original synthetic rules"
zone home -1 20 20 3
zone beacon -1 30 20 3
zone remote -1 90 90 4
objective reach primary "Reach beacon"
objective depot secondary "Destroy remote depot"
objective survive bonus "Keep scouts alive"
trigger init once
when timer 0
do spawn 0 unit 11000 2 home scouts
do spawn 1 building 11001 1 remote depot
do spawn 1 unit 11000 1 beacon visitor
do flag started 1
do reveal 0 remote
end
trigger ordered once
when flag started == 1
do counter sequence 1
do order 0 unit any scouts move beacon
do focus beacon
do dialogue "Dispatcher" "Go to beacon." "" ""
do music combat
end
trigger joined once
when timer 1
do transfer 1 unit any visitor 0
do order 0 unit any visitor attack-move home
end
trigger reached once
when enter 0 unit any scouts beacon
do objective reach complete
do flag reached 1
do order 0 unit any scouts patrol home
end
trigger left once
when exit 0 unit any scouts beacon
when flag reached == 1
do counter exits 1
do conceal 0 remote
end
trigger waves repeat
when interval 2
when counter waves < 2
do spawn 0 unit 11000 1 home reserves
do counter waves 1
end
trigger depotdead once
when death 1 building any depot >= 1
do objective depot complete
end
trigger lost once
when count 0 unit any scouts == 0
when flag started == 1
do objective survive failed
do defeat 0
end
trigger won once
when flag reached == 1
when counter exits >= 1
when death 1 building any depot >= 1
when resource 0 rice >= 1
when counter waves == 2
do objective survive complete
do victory 0
end
endmission
)MISSION");
        World w(missionCat,map,setup);
        MissionRuntime runtime(scripts.front(),w);
        check(runtime.group("scouts").size()==2 && runtime.group("depot").size()==1,"Mission initial groups were not spawned");
        check(runtime.counter("sequence")==1,"Mission declaration-order condition/action dependency failed");
        check(w.visible(0,{90,90}),"Mission reveal did not update real fog");
        auto cues=runtime.takeCues();
        check(cues.size()==3 && cues[0].kind==MissionActionKind::Focus && cues[1].kind==MissionActionKind::Dialogue &&
              cues[2].kind==MissionActionKind::Music && cues[1].dialogue.text=="Go to beacon." && cues[2].music=="combat",
              "Mission focus/dialogue/music cues missing or unordered");
        std::vector<MissionJournalEntry> journal;
        for (int i=0;i<160 && !w.over();++i) {
            if (i==5) {
                Command run{Command::SetRun,0,runtime.group("scouts")}; run.flag=true;
                journal.push_back({w.tick(),run}); w.issue(run);
            }
            w.step(); runtime.update(w); w.events.clear();
            if (i==49) {
                MissionSave saved{scripts.front().id,runtime.save(),scripts.front().fingerprint,w.tick(),w.stateHash(),journal};
                auto persisted=decodeMissionSave(encodeMissionSave(saved));
                World loaded(missionCat,map,setup); MissionRuntime restored(scripts.front(),loaded);
                replayMission(persisted,loaded,restored);
                check(loaded.stateHash()==w.stateHash() && restored.save()==runtime.save(),"Mid-mission replay round trip diverged");
                bool rejected=false;
                try {
                    World altered(missionCat,map,setup); MissionRuntime alteredRuntime(scripts.front(),altered);
                    auto damaged=persisted; damaged.worldHash^=1;
                    replayMission(damaged,altered,alteredRuntime);
                } catch (const std::exception&) { rejected=true; }
                check(rejected,"Mission replay accepted a damaged state hash");
                for (int k=0;k<20;++k) {
                    w.step(); runtime.update(w); w.events.clear();
                    loaded.step(); restored.update(loaded); loaded.events.clear();
                }
                check(loaded.stateHash()==w.stateHash() && restored.save()==runtime.save(),"Restored active trigger timer/area state diverged");
                i+=20;
            }
        }
        check(runtime.counter("reached")==1 && runtime.counter("exits")==1,"Mission area enter/exit did not follow moving scouts");
        check(runtime.group("visitor").size()==1 && w.get(runtime.group("visitor").front()) &&
              w.get(runtime.group("visitor").front())->owner==0,"Mission faction transfer did not change real ownership");
        check(runtime.group("reserves").size()==2 && runtime.counter("waves")==2,"Repeating timer did not spawn bounded reinforcement waves");
        check(!w.visible(0,{90,90}),"Mission conceal failed to persist");
        check(runtime.objectives()[0].state==ObjectiveState::Complete,"Mission primary objective did not complete");
        if (!runtime.group("depot").empty()) w.destroy(runtime.group("depot").front());
        w.step(); runtime.update(w);
        check(w.over() && w.isWinner(0) && runtime.objectives()[1].state==ObjectiveState::Complete,"Mission death/resource conditions did not resolve victory");
        World failure(missionCat,map,setup); MissionRuntime fail(scripts.front(),failure);
        for (int id:fail.group("scouts")) failure.destroy(id);
        failure.step(); fail.update(failure);
        check(failure.over() && !failure.isWinner(0) && fail.objectives()[2].state==ObjectiveState::Failed,"Mission loss did not resolve scripted defeat");
        bool malformed=false;
        try { parseMissionScripts("mission invalid \"Missing zones\" map 0 3 1\nobjective x primary x\ntrigger a once\nwhen timer 1\ndo focus nonexistent\nend\nendmission\n"); }
        catch (const std::exception&) { malformed=true; }
        check(malformed,"Malformed mission with missing zone accepted");
        auto proofDir=std::filesystem::current_path()/"generated"/"mission-tests";
        std::filesystem::create_directories(proofDir);
        auto progress=(proofDir/"progress.txt").string();
        completeMission(progress,"fixture"); completeMission(progress,"other"); completeMission(progress,"fixture");
        check(readMissionProgress(progress)==std::set<std::string>{"fixture","other"},"Mission unlock persistence did not survive repeat atomic writes");
        auto savePath=(proofDir/"session.save").string();
        auto encoded=encodeMissionSave({scripts.front().id,fail.save(),scripts.front().fingerprint,failure.tick(),failure.stateHash(),{}});
        writeMissionFile(savePath,encoded);
        check(readMissionFile(savePath)==encoded && decodeMissionSave(readMissionFile(savePath)).runtime==fail.save(),"Private mission file round trip failed");
        std::cout<<"generic_pack5_behavior_checked\n";
    }
    {
        auto path=std::filesystem::path(__FILE__).parent_path().parent_path()/"app/src/main/assets/missions/operations.mission";
        auto missions=parseMissionScripts(readMissionFile(path.string()));
        require(missions.size()==2 && missions[1].unlockAfter==missions[0].id,"Packaged mission branching metadata invalid");
        for (auto& script:missions) {
            auto t=loadTerrain(open,script.mapFile);
            MatchSetup setup; setup.players={{script.playerClan,false},{script.enemyClan,false}};
            setup.scripted=true; setup.spawnWildlife=false; setup.seed=script.seed;
            World w(catalog,t.map,setup); MissionRuntime r(script,w); r.takeCues();
            require(w.entities().size()==4,"Packaged mission spawned unexpected forces");
            if (script.id=="supply_route") {
                auto point=r.zoneCenter("survey"); w.issue({Command::Move,0,r.group("crew"),point});
            }
            for (int i=0;i<120*TickHz && !w.over();++i) { w.step(); r.update(w); r.takeCues(); w.events.clear(); }
            require(w.over() && w.isWinner(0),"Packaged independent mission could not be won: "+script.id);
        }
        std::cout<<"mission_assets_ok scenarios="<<missions.size()<<"\n";
    }
    require(parityFailures==0,"Combat and mission behavioral assertions failed");

    // 3. Verify Campaign maps (Kenji Dragon, Kenji Serpent, Winter of the Wolf, Tutorials) + LTE parsing!
    int missionsChecked = 0;
    for (auto cid : {CampaignId::KenjiDragon, CampaignId::KenjiSerpent, CampaignId::WinterOfTheWolf, CampaignId::Tutorials}) {
        const auto& list = campaignMissions(cid);
        require(!list.empty(), "Empty campaign list");
        auto ct = loadCampaignTerrain(open, list.front().mapFile);
        require(ct.map.width > 10 && ct.tiles.size() > 1, "Campaign terrain failed: " + list.front().mapFile);
        MatchSetup cs;
        cs.slots = {{list.front().playerClan, false, 0, 0, "Hero"}, {list.front().enemyClan, true, 1, 4, "Enemy"}};
        World cw(catalog, ct.map, cs);
        CampaignRunner runner(list.front(), cw);
        require(runner.heroEntityId() >= 0, "Campaign hero failed to spawn");
        ++missionsChecked;
    }
    Archive textArc(open("Interface/Interface_Text.H2O"));
    auto goals = parseLte(textArc.read("Text/ENG/Goals.lte"));
    require(!goals.strings.empty(), "Goals.lte parsed empty");
    std::cout << "campaign_ok campaigns=" << missionsChecked << " goals_lte=" << goals.strings.size() << "\n";

    // 4. Verify LAN Host + Client TCP Lobby & Deterministic Lockstep Turn Sync over loopback!
    net::LobbyState lobby;
    lobby.hostName = "HostPhone";
    lobby.mapFile = "[ZE] Crescent Island.bre";
    lobby.slots = {
        {net::LobbySlot::Kind::Human, 0, 0, 0, true, "HostPhone", "kenji"},
        {net::LobbySlot::Kind::Open,  3, 1, 4, false, "", "shinja"},
    };
    net::LanSession host, client;
    require(host.host(lobby, 27991), "LAN host failed");
    require(client.join("127.0.0.1", "ClientPhone", 3, 27991), "LAN client join failed");
    for (int i = 0; i < 40; ++i) {
        host.poll(); client.poll();
        if (client.localSlot() == 1 && host.lobby().slots[1].kind == net::LobbySlot::Kind::Human) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    require(client.localSlot() == 1, "LAN client did not get slot 1");
    host.startMatch(777);
    for (int i = 0; i < 40 && !client.lobby().started; ++i) {
        host.poll(); client.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    require(client.lobby().started && client.lobby().seed == 777, "LAN start broadcast failed");
    Command c{Command::Move, 1, {0}, {10.f, 12.f}};
    client.queueLocalCommand(c);
    bool synced = false;
    for (uint32_t turn = 0; turn <= 2; ++turn) {
        std::vector<Command> hc, cc;
        bool hOk = false, cOk = false;
        for (int tries = 0; tries < 50 && !(hOk && cOk); ++tries) {
            if (!hOk) hOk = host.stepTurn(turn, 0x1234, hc);
            if (!cOk) cOk = client.stepTurn(turn, 0x1234, cc);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        require(hOk && cOk, "LAN lockstep stalled on turn " + std::to_string(turn));
        if (turn == 2) synced = (!hc.empty() && hc.size() == cc.size() && hc[0].player == 1);
    }
    require(synced && !host.desyncDetected() && !client.desyncDetected(), "LAN lockstep command sync failed");
    std::cout << "lan_lockstep_ok slot=" << client.localSlot() << " synced=1\n";
    return 0;
}
