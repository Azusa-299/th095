#pragma once
#include <array>
#include <bitset>
#include <deque>
#include <map>
#include <string>
#include <vector>
#include "../formats/anm.hpp"
#include "../formats/ecl.hpp"
#include "../platform/input.hpp"
#include "../vm_diagnostics.hpp"

namespace th95::scene {
// Diagnostic switch for --replay-trace work: TH95_RNG_DEBUG=1 prints every ECL
// random draw and enemy spawn with its tick, so a trace can be compared against
// a retail RNG capture without a debugger on the port.
bool debugRandomDraws();
// TH095 enemy VM subset shared by every photo mission. Addresses in
// docs/lv1.md refer to the JP 1.02a executable; no executable is loaded.
class LevelSimulation {
public:
    struct Extension {int flags=0, a=0, b=0; float x=0,y=0; int concurrent=0;};
    // Retail keeps eight interpolator slots on every ECL context (+0xA4, 0x30
    // bytes each). ECL 0x24 installs one for a variable and the frame tail
    // advances every installed slot once per tick, writing the interpolated
    // value back through the variable's lvalue.
    struct InterpolationSlot {
        bool active=false;
        float timer=0;
        int duration=0,callbackIndex=0,easing=0;
        float parameters[4]{};
        // Retail stores the variable id as the raw float operand (10009.0f) and
        // resolves it as a float lvalue when the callback writes.
        float affectedVariable=0;
    };
    struct Thread {
        int script=-1; std::size_t pc=0; float time=0,wait=0;
        int callback=-1;
        std::array<int,8> integers{};std::array<float,8> floats{};
        std::array<int,4> counters{},intArguments{};std::array<float,4> arguments{};
        std::array<float,4> scratch{};
        std::array<InterpolationSlot,8> interpolation;
        struct Return {int script;std::size_t pc;float time;std::array<int,8> integers;std::array<float,8> floats;std::array<int,4> counters,intArguments;std::array<float,4> arguments,scratch;std::array<InterpolationSlot,8> interpolation;int callback;};
        std::vector<Return> stack;
    };
    struct Enemy {
        unsigned id=0;
        int slot=0;
        bool alive=true,boss=false,hidden=false,collision=false,entered=false;
        int retirePhase=0;
        // Retail enemy+11252 window: bit 0x40 is cleared by ECL 0x50 bit 0 and
        // set by 0x51 bit 0 (attack/target window; on by default like the
        // constructor sets it); bit 0x4 is the contact-collision flag; bit 0x10
        // hides the enemy from both the render list and the shutter target scan;
        // bit 0x4000000 is the inverse of the "free the slot once it leaves the
        // field" check that ECL 0x51 bit 4 enables.
        bool attackable=true;
        bool boundsEnabled=false;
        bool boundsCheck=false;
        float x=0,y=0,vx=0,vy=0,angle=0,speed=0,angularVelocity=0,acceleration=0;
        float worldX=0,worldY=0;
        float startX=0,startY=0,deltaX=0,deltaY=0,moveTime=0,moveDuration=0;
        float minX=-192,minY=0,maxX=192,maxY=448,shotX=0,shotY=0;
        float hitWidth=24,hitHeight=24;int moveMode=0,ease=0,animation=2,lastDirection=-1;
        int photoCount=0,shotSound=7,transformSound=24;
        // 0x414580's lock timer is context +0x60, i.e. the ECL variable 10022
        // (thread.counters[2]). ECL 0x77 (op 119) installs that handler on the
        // declaration block and 0x40F375 calls it once per enemy tick, so the
        // 120-frame countdown is visible to scripts through 10022.
        int renderGroup=0;
        // Retail words enemy+10330 (ECL 112) and enemy+566 (ECL 124). Both are
        // read by later engine paths that LV2 does not exercise, so they are
        // stored as-is until those consumers are ported.
        // +10330 is the capture script id read by 0x4168D0 as a *signed short*.
        // A negative value makes the capture set flag bits 8..9 (the 1 -> 2
        // countdown 0x415970 frees two tasks later) instead of redirecting the
        // ECL context, so the default must not be 0: only the fifteen scripts
        // that carry ECL op 0x70 opt in.
        int word10330=-1,word566=0;
        // Retail gates the ECL 0x53/0x54 spawn family on enemy+10584 > 0; the
        // constructor leaves it positive and no shipped script lowers it.
        int spawnGate=1;
        std::array<int,10> photoThreshold{{-1,-1,-1,-1,-1,-1,-1,-1,-1,-1}},photoScripts{};
        int pendingPhotoScript=-1;
        float cooldown=0,warning=0,warningDuration=0;
        // 0x40 flag of enemy+11256 plus the +11264/+11268 timer armed by
        // ECL opcode 143; retail address counts it down each tick.
        bool spawnCircle=false;float spawnCircleTimer=0;
        std::array<int,32> interrupts{};
        std::array<Extension,18> extensions{};
        Thread main;std::array<Thread,16> async;
        // Retail keeps the enemy's own ANM objects at enemy+8 and advances them
        // at the end of every enemy update (0x43A600), so their random
        // instructions draw from the shared stream between the ECL draws of two
        // enemies. ECL 0x36/0x37, 0x38 and 0x3A all write this slot array.
        std::array<format::AnmAnimation,6> visuals;
        std::array<int,6> visualScripts{{-1,-1,-1,-1,-1,-1}};
        // 0x412190 stores six direction scripts; they are alternatives for the
        // same ANM object, not six objects to advance in parallel.
        std::array<int,6> directionScripts{{-1,-1,-1,-1,-1,-1}};
        // ECL 0x6D registers the enemy in one of the eight boss/photo-target
        // slots and stores the slot index at enemy+0x2be5; variable 10082/10083
        // reads photoTargets[0].
        int photoTargetSlot=-1;
        std::array<unsigned,2> independentAnimations{};
    };
    struct Bullet {
        unsigned id=0;
        int slot=0;
        bool alive=true;float x=0,y=0,angle=0,speed=0,radius=4,age=0,vx=0,vy=0;
        int type=0,color=0,flags=0,extension=0;float extensionTime=0;
        // +0x330 starts at zero; only an active 0x1000000 extension descriptor
        // writes it (retail 0x406C01). Bullets whose emit mask omits that
        // service keep group 0.
        int group=0,controlFlags=2;
        bool cancelling=false;
        int sound=24;
        bool appearing=false;
        float grace=0;
        format::AnmAnimation animation;
        struct Active {Extension effect;float time=0,angle=0,speed=0;int repeats=0;bool finished=false;};
        std::vector<Active> active;
        std::array<Extension,18> extensions{};
    };
    struct Laser {
        enum State {Active=2, Startup=3, Growing=4, Fading=5};
        unsigned id=0;
        float x=0,y=0,vx=0,vy=0,angle=0,length=0,width=0,speed=0;
        float tailOffset=0,maximumLength=0,terminalDistance=0,maximumWidth=0;
        float angularVelocity=0;
        float timer=0;
        int startupDuration=0,growthDuration=0,sustainDuration=0,fadeDuration=0;
        State state=Active;
        int type=0,color=0;
        bool rotating=false,followPhotoTarget=false,erased=false;
        // ECL 0x76 services 10/14/17 spawn a callback beam: a stationary,
        // photo-capturable column that runs the same startup/grow/active/fade
        // clock as the rotating family, keeps its maximum length when the
        // shutter cuts it (so it re-extends), and never damages the player.
        bool callbackBeam=false;
        format::AnmAnimation body,tail;
    };
    bool load(const std::vector<uint8_t>& ecl,const std::vector<uint8_t>& sht,int mission);
    void update(const platform::InputState& input);
    void restart();
    // A replay restores the recorded RNG seed before its first input tick.
    uint16_t seed() const{return uint16_t(m_seed);}
    float playerSpeedScale() const{return m_playerSpeedScale;}
    void setSeed(uint16_t seed){m_seed=seed;}
    void setBulletAnimations(const format::AnmTexture &animations){m_bulletAnimations=&animations;}
    void setEnemyEffectAnimations(const format::AnmTexture &animations){m_enemyEffectAnimations=&animations;}
    // Retail keeps one global 16-bit stream (word_4BE208) shared by the ECL VM
    // and the ANM VM. Effect creation draws from it too (0x41D460 uses
    // 0x41B4D0/0x41B4A0), so replay determinism requires the same draws.
    float nextUnit(){return unit();}
    float nextSignedUnit(){return unit()*2.0f-1.0f;}
    const std::deque<Enemy>& enemies() const{return m_enemies;}
    const std::deque<Bullet>& bullets() const{return m_bullets;}
    const std::vector<Laser>& lasers() const{return m_lasers;}
    struct IndependentAnimation {unsigned id=0;format::AnmAnimation animation;};
    const auto& independentAnimations() const{return m_independentAnimations;}
    struct ChargeItem {
        unsigned id=0,color=0;
        float x=0,y=0,vx=0,vy=0,age=0,speed=0;
    };
    const auto& chargeItems() const{return m_chargeItems;}
    float playerX=0,playerY=480,cameraX=0,cameraY=400,charge=0.5f;
    float photoWidth=256,photoHeight=192,timeScale=1,remaining=0;
    float displayedRemaining=0;
    int frames=0,playerAnimation=0,playerAimSprite=24,cameraState=0,photos=0,attempts=0,requiredPhotos=0;
    int score=0,highScore=0,lastPhotoScore=0;
    int calculatedPhotoScore=0;
    int diagnosticPhotoBase=0,diagnosticCapturedEnemies=0;
    int photoTargets=0,photoBullets=0,photoResultTicks=0;
    bool photoSuccess=false,photoSelf=false;
    float photoDistanceMultiplier=1.2f;
    bool targetInFrame() const;
    bool aimBoxHasBoss() const;
    // photoTargets[slot] resolved to the live enemy registered there by ECL
    // 0x6D. Retail's trace field and variables 10082/10083 both read slot 0.
    const Enemy* photoTarget(int slot) const;
    int shutterFlashTicks() const {return m_flashTicks;}
    unsigned shutterFlashAlpha() const {
        return m_flashTicks>0?192u-(kShutterFlashDuration-m_flashTicks)*192u/kShutterFlashDuration:0u;
    }
    bool cleared=false,dead=false,paused=false;
    // level+0xFC bit 0x400 also makes the background task skip its world update
    // (the caller of 0x402680 tests it), so the 3D ANMs freeze with the player.
    bool playerLocked() const {return m_playerLock;}
    // Fatal only: a script or table the scene cannot run without is missing.
    // Unsupported opcodes and variables are recorded in diagnostics() and the
    // frame keeps advancing, matching the retail VM's record-and-continue.
    bool fault=false;
    const std::vector<vm::Diagnostic> &diagnostics() const {return m_diagnostics;}
    unsigned diagnosticCount(vm::Fault kind) const;
    unsigned unsupportedCount() const;
    // Incremented when the player is hit so the scene can create the retail
    // bullet.anm death burst exactly once, even after the simulation enters
    // the outcome state.
    unsigned collisionEvent=0;
    enum class CollisionKind {None,Bullet,Enemy,Laser};
    struct CollisionSource {
        CollisionKind kind=CollisionKind::None;
        unsigned id=0;
        float x=0,y=0;
    };
    const CollisionSource& collisionSource() const {return m_collisionSource;}
    // Bumped for every shutter, including the automatic slot-10 discard when the
    // charge runs out. The result page follows this, not attempts (retail does not
    // count an automatic shutter as an attempt).
    unsigned shutterEvent=0;
    float collisionX=0,collisionY=0;
    uint16_t collisionSeed=1;
    float collisionAnimationScale=1;
    // ECL opcode 104 stores the declared spell-card name as a 48-byte CP932
    // string XOR 0xAA (retail routine). The scene paints it through text.anm
    // script 30 (CardInf). spellEvent changes on declare and on clear so the
    // scene starts or interrupts the banner exactly once per transition.
    std::string spellName;
    unsigned spellEvent=0;
    bool spellActive=false;
    float failureAge=0,successAge=-34;
    bool outcomeReady()const{return dead?failureAge>=30:m_successResultReady;}
    // The shutter result freezes the level/enemy/bullet tasks and every ANM for
    // 35 frames. In state 2 the aiming clock is held at 1 for exactly that
    // window (retail player+0x29C4 stays 1 while the result page animates), so
    // the hold counter is the freeze source; state 4 keeps the clock test.
    bool shutterFrozen() const{
        if(cameraState==2)return m_taskFreeze>0;
        return cameraState==4&&m_cameraClock<=36;}
    // color is the retail ARGB tint (bullet.anm object +544); zero keeps the
    // animation's own colours. Photographed enemies spawn five coloured copies
    // of script 288, one per palette entry.
    // 0x41D460 seeds each script 288 spark slot with a random horizontal
    // drift (-1..1) and downward speed (2..4). The draws happen when the slot
    // is created, so they belong to the global stream and are captured here.
    struct EffectEvent {
        int script;
        float x,y;
        unsigned follow=0,color=0;
        bool enemyAnimation=false;
        uint16_t seed=1;
        bool initializedDuringUpdate=false;
        bool shutterBurst=false;
    };
    const auto& effects()const{return m_effects;}
    int bulletCount() const {return m_bulletCount;}
    unsigned emitted=0,executed=0;
    unsigned volleyEvent=0;
    float volleyX=0,volleyY=0;
    // Original retail routines coalesce up to 128 positions per sound/tick.
    struct SoundEvent {int id;float x;bool stop;int count=1;};
    const std::vector<SoundEvent>& sounds()const{return m_sounds;}
    bool charging()const{return m_charging;}
    bool focused=false;
    float scoreMultiplier=1;
    bool invulnerable=false; // Diagnostic fixture only; never enabled by normal gameplay.
private:
    static float normalizeAngle(float angle);
    float variable(Enemy&,Thread&,int id);
    int integerVariable(Enemy&,Thread&,int id);
    void assign(Enemy&,Thread&,int id,float value,bool integer);
    void run(Enemy&,Thread&);
    void advanceInterpolation(Enemy&,Thread&);
    void runCallback(Enemy&,Thread&,int callback);
    void move(Enemy&);
    void prepareEnemyMovement(Enemy&);
    void advanceEnemyAnimation(Enemy&);
    void setEnemyScript(Enemy&,int slot,int script);
    void advanceEnemyPolarVelocity(Enemy&);
    void emit(Enemy&,Thread&,const format::EclCommand&);
    struct BulletPattern {
        float x=0,y=0,angle=0,spread=0,speed=0,speed2=0;
        int type=0,color=0,count=0,layers=0,mode=0,flags=0,extension=0;
        int shotSound=0,transformSound=-1;
        std::array<Extension,18> extensions{};
    };
    void emitPattern(const BulletPattern&);
    void spawn(int script,float x,float y,const Thread* parent=nullptr);
    void photograph();
    void runShutterErase();
    void advanceShutterErase();
    void spawnChargeItem(float x,float y,unsigned color);
    void advanceChargeItems();
    void advancePhotoResult();
    void advancePlayerAndCamera(const platform::InputState &input);
    void advanceActivePlayer(float dx, float dy, bool shooting);
    void quantizePlayerPosition();
    void advanceCameraCharge(bool shooting, bool shootPressed);
    void advanceWorld();
    void updateAimPose();
    void startBulletAnimation(Bullet &bullet, int interrupt);
    void startBulletTransform(Bullet &bullet);
    float bulletSpriteWidth(const Bullet &bullet) const;
    void advanceBulletsAndCollisions(bool shutterFrozen);
    void spawnStraightLaser(Enemy&,Thread&,const format::EclCommand&,bool aimed);
    void spawnRotatingLaser(Enemy&,Thread&,const format::EclCommand&);
    void spawnMovingLaser(Enemy&,Thread&,const format::EclCommand&);
    void spawnAdvancedLaser(Enemy&,Thread&,const format::EclCommand&,int);
    void spawnCallbackLaser(Enemy&,Thread&,int sustain);
    void advanceLasers();
    int laserPhotoCount() const;
    void eraseLasers();
    bool laserHitsPlayer(const Laser&) const;
    void finishTick();
    void tickBullet(Bullet&);
    void hitPlayer(const CollisionSource&);
    int allocateBulletSlot();
    void deactivateBullet(Bullet &bullet);
    void clearBullets();
    void cancelBullets();
    void cancelLasers();
    void sound(int id,float x=0,bool stop=false);
    void advanceActors();
    void recordFault(vm::Fault kind,uint16_t opcode=0,uint32_t offset=0,int detail=0);
    uint32_t random();float unit();
    // Last executed ECL command, for the TH95_RNG_DEBUG draw trace.
    int m_debugOpcode=0;uint32_t m_debugOffset=0;
    format::EclFile m_ecl;
    std::deque<Enemy> m_enemies;
    std::array<Enemy*,128> m_enemyBySlot{};
    // photoTargets[8]: boss slots registered by ECL 0x6D, in spawn order. The
    // entries hold enemy ids because the deque can reallocate.
    std::array<unsigned,8> m_photoTargets{};
    static constexpr int kBulletSlots = 1600;
    std::bitset<kBulletSlots> m_occupiedBulletSlots;
    int m_nextBulletSlot = 0;
    int m_bulletCount = 0;
    // Stable objects permit extension 0x400000 to append children while a
    // parent is updating. The retail manager visits physical slots, including
    // newly occupied later slots, rather than insertion order.
    std::deque<Bullet> m_bullets;
    std::array<Bullet*,kBulletSlots> m_bulletBySlot{};
    // Retail never clears the pool's +0x330 when a slot is reused; a bullet
    // that does not carry the 0x1000000 extension inherits the previous
    // occupant's group. Keep it per physical slot instead of per bullet.
    std::array<int,kBulletSlots> m_bulletSlotGroups{};
    std::vector<Laser> m_lasers;
    std::deque<IndependentAnimation> m_independentAnimations;
    std::array<ChargeItem,150> m_chargeItems{};
    std::vector<SoundEvent> m_sounds;
    std::vector<EffectEvent> m_effects;
    const format::AnmTexture* m_enemyEffectAnimations=nullptr;
    CollisionSource m_collisionSource;
    // 0x42AD60 (photo manager, priority 8) runs 0x407C90 three frames after the
    // shutter and then every frame: every bullet still touching the frozen photo
    // rectangle is erased and becomes a 294 burst plus one 288 spark.
    const format::AnmTexture* m_bulletAnimations=nullptr;
    bool m_erasing=false;
    bool m_successResultReady=false;
    struct PendingBurst {EffectEvent event; float clock=2;};
    std::vector<PendingBurst> m_pendingShutterBursts;
    int m_eraseTicks=0;
    static constexpr int kShutterFlashDuration=15;
    int m_flashTicks=0;
    float m_eraseX=0,m_eraseY=0,m_eraseHalfWidth=0,m_eraseHalfHeight=0;
    std::size_t m_timeline=0;
    float m_clock=0,m_cameraClock=0,m_chargeClock=0,m_cameraDistance=56,m_cameraAngle=-2;
    // 0x430AB0 keeps the player position sampled on the previous camera tick at
    // camera+733..735; the free follow turns toward that real displacement.
    float m_previousPlayerX=0,m_previousPlayerY=0;
    // Retail zeroes the player speed scale for the shutter result sequence
    // (0x42F190 multiplies by player+10776; the memory trace shows the player
    // pinned from the shutter until the frame-35 leaf event).
    int m_shutterHold=0,m_taskFreeze=0;
    // ECL 0x76 service 9 (0x413DA0) creates effect type 0x4374B0 "particle 29".
    // 0x4374B0 advances a clock through 0x41B8A0 (float accumulator + timeScale,
    // int elapsed) and spawns one particle while int(elapsed) is below
    // grow+hold+fade, drawing two global values per particle. The clock and the
    // lifetime are owned by the effect manager, not by the spawning enemy, so
    // they live on the level. Freezing (level+0xFC bits) pauses both.
    int m_particleTrailTotal=0;
    float m_particleTrailElapsed=0;
    // level+252 bit 0x400: the ECL 0x77 service 18/19 pair disables the whole
    // player task (movement, camera, charge clock) for a scripted cutscene.
    bool m_playerLock=false;
    float m_playerSpeedScale=1;
    float m_fast=5,m_slow=2.3f,m_fastDiagonal=2.8284271f,m_slowDiagonal=1.4142135f;
    float m_hit=1,m_graze=1.4f,m_itemReach=12;
    int m_chargeHeld=0,m_shiftReleased=0,m_previousHorizontal=0,m_mission=0;
    float m_cameraAge=0;
    int m_previousCameraAge=0;
    uint16_t m_seed=1;
    unsigned m_nextId=1;
    std::array<float,4> m_globals{};
    std::array<int,4> m_globalIntegers{};
    std::vector<vm::Diagnostic> m_diagnostics;
    std::map<vm::Fault,unsigned> m_diagnosticCounts;
    bool m_charging=false,m_shootWasHeld=false,m_targetInFrame=false;
};
}
