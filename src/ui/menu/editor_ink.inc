// Fixed script hints, status messages and timing labels use bright hues on
// the original dark surface. Keep those hues legible on light palettes.
// Do not pass game data, swatches, textures or hitbox geometry here.
inline float editorInkScale = 1.f;
inline ImVec4 editorInk(ImVec4 color) {
  if (editorInkScale < 1.f) {
    color.x *= editorInkScale;
    color.y *= editorInkScale;
    color.z *= editorInkScale;
  }
  return color;
}
