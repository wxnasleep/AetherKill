// Direct3D 9, Shader Model 3. Compiled into the ASI at build time.
float4 Parameters : register(c0);
sampler2D Source : register(s0);
sampler2D Visibility : register(s1);

float4 SoftParticle(float4 color : COLOR0, float2 uv : TEXCOORD0) : COLOR0 {
    float2 p=uv*2-1;
    float radius=dot(p,p);
    float core=exp2(-radius*10);
    float halo=exp2(-radius*4)*0.28;
    float fade=saturate((1-radius)*4);
    return float4(color.rgb*(core+halo)*color.a*2*fade,0);
}
float4 Shard(float4 color : COLOR0, float2 uv : TEXCOORD0) : COLOR0 {
    float edge=min(min(uv.x,uv.y),1-uv.x-uv.y);
    float rim=1-smoothstep(0,0.08,edge);
    return float4(color.rgb*color.a*(0.45+rim*1.2),0);
}
float4 Solid(float4 color : COLOR0) : COLOR0 { return color; }
float4 Mask() : COLOR0 { return 1; }
float4 Blur(float2 uv : TEXCOORD0) : COLOR0 {
    float2 d=Parameters.xy;
    float4 c=tex2D(Source,uv)*0.227027;
    c+=(tex2D(Source,uv+d*1.384615)+tex2D(Source,uv-d*1.384615))*0.316216;
    c+=(tex2D(Source,uv+d*3.230769)+tex2D(Source,uv-d*3.230769))*0.070270;
    return c;
}
float4 Composite(float2 uv : TEXCOORD0) : COLOR0 {
    clip(tex2D(Visibility,uv).r-.999);
    float3 c=tex2D(Source,uv).rgb*Parameters.z;
    // Compress hot bloom values without changing the game's exposure.
    return float4(c/(1+c*0.5),0);
}
