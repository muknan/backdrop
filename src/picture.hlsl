// One pass per video frame: places the picture (fit, zoom, position, flip, rotation), turns video colours into
// screen colours, then applies the wallpaper's look. The look steps are the same ones the interface previews with.
cbuffer Picture : register(b0) {
  float4 place;     // screen pixel -> 0..1 inside the picture: scale.xy, offset.xy
  float4 turn;      // rotation of the recording
  float4 area;      // the visible part of the decoded surface: scale.xy, offset.xy
  float4 edge;      // furthest texture position that is still picture: min.xy, max.xy
  float4 yuv[3];
  float4 look[24];  // up to 8 colour steps, 3 rows each
  float4 info;      // x: colour steps, y: chroma shift, z: 1 for a still picture, w: which smaller version of it to use
};
Texture2DArray<float> luma : register(t0);
Texture2DArray<float2> chroma : register(t1);
Texture2D<float4> photo : register(t2);
SamplerState smooth : register(s0);

float4 vs(uint i : SV_VertexID) : SV_Position { return float4(i == 1 ? 3 : -1, i == 2 ? -3 : 1, 0, 1); }

float4 ps(float4 p : SV_Position) : SV_Target {
  float2 q = p.xy * place.xy + place.zw;
  if (any(q < 0) || any(q > 1)) return float4(0, 0, 0, 1);
  q -= 0.5;
  float2 t = float2(dot(q, turn.xy), dot(q, turn.zw)) + 0.5;
  t = clamp(t * area.xy + area.zw, edge.xy, edge.zw);
  float4 c = 1;
  [branch] if (info.z > 0) c.rgb = photo.SampleLevel(smooth, t, info.w).rgb;
  else {
    float4 v = float4(luma.SampleLevel(smooth, float3(t, 0), 0), chroma.SampleLevel(smooth, float3(t.x + info.y, t.y, 0), 0), 1);
    c.rgb = saturate(float3(dot(yuv[0], v), dot(yuv[1], v), dot(yuv[2], v)));
  }
  int steps = (int)info.x;
  [loop] for (int i = 0; i < steps; i++) c.rgb = saturate(float3(dot(look[i * 3], c), dot(look[i * 3 + 1], c), dot(look[i * 3 + 2], c)));
  return c;
}
