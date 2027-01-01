// For recordings: screen colours into video colours, one recording over another, and the small grey pictures that are
// compared to find where a wallpaper repeats.
Texture2D<float4> screen : register(t0);
Texture2DArray<float> lumaA : register(t1);
Texture2DArray<float2> chromaA : register(t2);
Texture2DArray<float> lumaB : register(t3);
Texture2DArray<float2> chromaB : register(t4);
SamplerState smooth : register(s0);
cbuffer How : register(b0) { float2 size; float over; float spare; };                // size: of the whole picture. over: how much of B

float4 vs(uint i : SV_VertexID) : SV_Position { return float4(i == 1 ? 3 : -1, i == 2 ? -3 : 1, 0, 1); }

float y(float4 p : SV_Position) : SV_Target { return (16 + 219 * dot(screen.SampleLevel(smooth, p.xy / size, 0).rgb, float3(0.2126, 0.7152, 0.0722))) / 255; }
float2 uv(float4 p : SV_Position) : SV_Target {                                      // colour sits level with the left pixel of each pair
  float3 c = screen.SampleLevel(smooth, (p.xy * 2 - float2(0.5, 0)) / size, 0).rgb; float l = dot(c, float3(0.2126, 0.7152, 0.0722));
  return (128 + 224 * float2((c.b - l) / 1.8556, (c.r - l) / 1.5748)) / 255;
}
float mixy(float4 p : SV_Position) : SV_Target { int4 at = int4(p.xy, 0, 0); return lerp(lumaA.Load(at), lumaB.Load(at), over); }
float2 mixuv(float4 p : SV_Position) : SV_Target { int4 at = int4(p.xy, 0, 0); return lerp(chromaA.Load(at), chromaB.Load(at), over); }
float small(float4 p : SV_Position) : SV_Target {                                    // 160 x 100, each dot the average of what it stands for
  float s = 0; for (int i = 0; i < 8; i++) for (int j = 0; j < 8; j++) s += lumaA.SampleLevel(smooth, float3((floor(p.xy) + (float2(i, j) + 0.5) / 8) / float2(160, 100), 0), 0); return s / 64;
}
