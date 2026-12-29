#version 450
// The vertex shader of tests/homebrew/triangle.c, translated by hand: a position and a color, both passed on.
layout(location = 0) in vec4 r1;
layout(location = 1) in vec4 r2;
layout(location = 0) out vec4 parameter0;
layout(push_constant) uniform Settings { float halfZ; };
void main() {
  gl_Position = r1;
  if (halfZ == 0) gl_Position.z = (r1.z + r1.w) * 0.5;  // the Wii U counts depth from -1 to 1, Vulkan from 0 to 1
  parameter0 = r2;
}
