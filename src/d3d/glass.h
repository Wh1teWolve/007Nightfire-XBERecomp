#pragma once
#include <string>

#include "d3d/backend_common.h"
#include "d3d/d3d8.h"
#include "d3d/surfaces.h"

// The glass of a gun's scope: on the gun itself, which mirrors the scene as it is held, and over the zoomed view, faint (glass_hlsl.h). For the view the game side draws the scope's four
// quarters with a marker texture (game::GlassTexture), and the draw gets its shader here. The setting SCOPE
// REFLECTIONS.
namespace gpu::glass {

// the view whose draws follow, and where the light on its gun comes from, for the draws with a lens: SceneView's lamp
void See(const SceneView& v);
float Lamp();

bool Glass(const State& s, uint32_t surface);  // whether the draw is a scope's glass
std::string PixelHlsl(std::string s);          // its pixel shader, from the plain one
// the kind of a gun's texture that has the glass of its scope on it, or of a light of our models (Glow), 0 for other draws
uint32_t Lens(const State& s, const Assembled& a, uint32_t surface);
// the pixel shader of such a gun; its vertex shader is gold::VertexHlsl's
std::string LensPixelHlsl(std::string s, uint32_t kind);

}  // namespace gpu::glass
