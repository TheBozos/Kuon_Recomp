// Kuon's GIF packets drawn natively (runtime/kuon_gs.cpp): the game's display lists read as data, their
// primitives drawn by BozoEngine's renderer (docs/RECOMP_NOTES.md, "Drawing").
#pragma once
#include <cstdint>
#include <cstddef>

#include <memory>
#include <vector>

namespace bozo::state { class Archive; }
namespace bozo::render { struct Texture; }

namespace kuon::gs
{
    // Whose packets they are, for a widescreen frame: VU1's (the 3D, already widened) or the game's own.
    enum class Path : uint8_t { Direct, Vu1 };
    // A frame's drawing: begin, the packets in the order the GS takes them, end (publishes the frame).
    void beginFrame();
    // GIF packets (PATH3: the GIF channel's chain; PATH2: VIF1's DIRECT payloads): tags and their data.
    void packets(const uint8_t *data, size_t bytes, Path path = Path::Direct);
    // The drawing that follows is an object the game's camera leaves out (kuon_port.cpp): kept only where the 4:3 picture
    // does not show it. 0: any other drawing.
    void setHidden(uint16_t object);
    bool hiddenShown(uint16_t object); // whether the last frame kept it (any thread)
    // Whether a movie played when the packets that follow were sent (its pictures are not the game's textures).
    void setMovie(bool playing);
    // The cutscenes' afterimage (0x185000): the frame drawn small into the buffer at block 0x2a00, and the last frame's
    // small picture blended over the screen. The game keeps the two in RAM through sceGsExecStoreImage; here each is an
    // image of the renderer's. 1, 2: the drawing that follows makes small picture 0, 1; 3, 4: it shows picture 0, 1.
    void setTrail(uint8_t part);

    // Widescreen (the Video tab's, or KUON_WIDESCREEN=1 for 16:9, =21:9 or any W:H): the camera's projection widened
    // (kuon_port.cpp) to the picture's shape, and a frame shown in that shape with the 2D narrowed back to its own.
    // A shape is width / height; 0 is the game's 4:3.
    extern float (*widescreenWanted)();           // the player's setting (set by the window build)
    extern bool (*widescreenHudCentred)();        // the HUD within a 16:9 area in the middle of a wider picture
    extern void (*widescreenShown)(float aspect); // a frame's shape to the window (set by the window build)
    float widescreenAspect();
    // The camera's view was built this wide, for: the game's rooms; a menu whose 3D is a backdrop (cloths; not widened, so
    // stretched with the picture); a menu with figures before a cloth (widened for them, the cloth spread over the width).
    enum class View : uint8_t { Room, Menu, Figures, Puzzle };
    void noteView(float aspect, View view);
    void shown(float aspect);    // the picture about to be presented has this shape (a movie: 0)
    void endFrame();
    // A movie's field: its picture, with the subtitles' GIF packets over it. The movies are 640 x 448; a film's (all but
    // the opening) has black bars above and below: a wide picture shows the film as large as fits, the bars cut.
    void movieFrame(std::shared_ptr<const bozo::render::Texture> picture, bool film, const std::vector<uint32_t> &subtitles);
    // The port's own pages (kuon_menu.cpp): GIF packets drawn over the frame about to end and those after it, until others
    // are set (none: nothing). Their coordinates: 448 lines, `width` across the whole picture.
    void setPanel(std::vector<uint32_t> packets, float width);
    // The frame drawn so far published and the next begun (the game's field wait); packets begin a frame if none is.
    void nextFrame();
    // A PSMCT32 rectangle of the GS's memory as the reader holds it (the game's readbacks: sceGsExecStoreImage).
    void storeImage(uint32_t bp, uint32_t bw, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t *out);
    // KUON_TRACE_GS=1: a line per frame (primitives, batches, textures decoded, uploads).
    void report(uint64_t frame);
    // The frames begun so far (the traces' clock).
    uint64_t frame();
    // A save state's part: the GS's memory and registers, the screens learnt. The texture cache is rebuilt on load.
    void serialize(bozo::state::Archive &a);
    // A reboot of the game (LoadExecPS2 of itself or of the network programs): the GS as at power-on.
    void reset();
}
