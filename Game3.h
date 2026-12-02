#pragma once
#include "IDX.h"
#include <wrl.h>
#include <d3d12.h>
#include "d3dx12.h"
#include <DirectXMath.h>
#include <vector>
#include <chrono>

class Game3 : public IDX
{
public:
	
	UINT LoadTextureFile(const std::wstring& path, std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& keepAlive, const std::wstring& mrPath = L"");
	Game3(UINT width, UINT height, std::wstring name);

	virtual void OnInit();
	virtual void OnUpdate();
	virtual void OnRender();
	virtual void OnDestroy();
	virtual void OnMouseWheel(float delta);
	void StepPhysics(float dt);
private:

	static const UINT FrameCount = 2;
	static const UINT MaxTextures = 8;
	std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> m_textures;
	struct Vertex
	{
		DirectX::XMFLOAT3 position;
		DirectX::XMFLOAT4 color;
		DirectX::XMFLOAT2 uv = { 0.0f, 0.0f };
		DirectX::XMFLOAT3 normal = { 0.0f, 0.0f, 1.0f };
		DirectX::XMFLOAT4 tangent = { 1, 0, 0, 1 };
	};
	//Pipeline Value
	CD3DX12_VIEWPORT m_viewport;
	CD3DX12_RECT m_scissorRect;
	Microsoft::WRL::ComPtr<IDXGISwapChain3> m_swapChain;
	Microsoft::WRL::ComPtr<ID3D12Device> my_device;
	Microsoft::WRL::ComPtr<ID3D12CommandQueue> m_commandQueue;
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_rtvHeap;
	Microsoft::WRL::ComPtr<ID3D12Resource> m_renderTargets[FrameCount];
	Microsoft::WRL::ComPtr<ID3D12CommandAllocator> m_commandAllocator;
	Microsoft::WRL::ComPtr<ID3D12RootSignature> m_rootSignature;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> m_pipelineState;
	Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> m_commandList;
	UINT m_rtvDescriptorHeapSize;

	//Depth
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_dsvHeap;
	Microsoft::WRL::ComPtr<ID3D12Resource> m_depthBuffer;

	//App Resource
	Microsoft::WRL::ComPtr<ID3D12Resource> m_vertexBuffer;
	D3D12_VERTEX_BUFFER_VIEW m_vertexBufferViews;
	Microsoft::WRL::ComPtr<ID3D12Resource> m_indexBuffer;
	D3D12_INDEX_BUFFER_VIEW m_indexBufferView = {};

	struct Particle3D
	{
		DirectX::XMFLOAT3 pos, vel;
		float life, maxLife, size;
	};
	static const UINT MaxParticles = 1000;
	static const UINT MaxFxQuads = MaxParticles + 8;   // частицы + ореолы

	static const int MaxLights = 8;

	struct PointLight
	{
		DirectX::XMFLOAT3 pos;   float range;      // позиция + радиус действия
		DirectX::XMFLOAT3 color; float intensity;  // цвет + яркость
	};

	struct LightData
	{
		DirectX::XMFLOAT4 ambient;   // фоновый свет
		int   count;
		float pad[3];
		PointLight lights[MaxLights];
		DirectX::XMFLOAT4X4 lightVP;
	};

	// в классе:
	Microsoft::WRL::ComPtr<ID3D12Resource> m_lightBuffer;
	LightData* m_lightMapped = nullptr;

	struct Constants
	{
		DirectX::XMFLOAT4X4 mvp;
		DirectX::XMFLOAT4X4 world;
		float time;
		float pulse;
		float mode;      // 0 = объект с освещением, 1 = свечение
		float pad;
		DirectX::XMFLOAT4 lightDir;   // направление, В КОТОРОМ летит свет
		DirectX::XMFLOAT4 camPos;     // положение камеры (для блика)
		DirectX::XMFLOAT4 material = { 0.0f, 0.5f, 0.0f, 0.0f };
	};
	Constants m_constants = {};
	UINT m_textureCount = 1;                  // пара 0 занята процедурной шахматкой
	UINT m_srvInc = 0;
	DirectX::XMFLOAT4X4 m_worldCube, m_worldSphere, m_identity;
	float m_time = 0.0f;

	DirectX::XMFLOAT4X4 m_viewProj;
	DirectX::XMFLOAT3 m_camRight, m_camUp;

	Microsoft::WRL::ComPtr<ID3D12PipelineState> m_pipelineStateGlow;

	std::vector<Particle3D> m_particles;
	float m_spawnAccum = 0.0f;
	Microsoft::WRL::ComPtr<ID3D12Resource> m_fxBuffer;
	UINT32* m_fxMapped = nullptr;
	D3D12_VERTEX_BUFFER_VIEW m_fxView = {};
	UINT m_fxVertexCount = 0;

	void AddBillboard(std::vector<Vertex>& v, DirectX::XMFLOAT3 c, float size, DirectX::XMFLOAT4 col);
	void UpdateEffects(float dt);
	struct DirLight
	{
		DirectX::XMFLOAT3 dir = { 0.5f, -0.7f, 0.6f };
		float distance = 25.0f;
	};

	std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> m_normalMaps;
	void SetNormalSlot(UINT k, const UINT8* px, int w, int h,
		std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& keepAlive);
	std::vector<UINT8> GetNormalData();

	void SetMRSlot(UINT k, const UINT8* px, int w, int h, std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& keepAlive);

	std::vector<UINT8> GetMRData();

	struct Camera
	{
		float yaw = 0.0f, pitch = 0.2f, radius = 6.0f;   // подставь свои прежние стартовые значения
		DirectX::XMFLOAT3 target = { 0, 0, 0 };

		DirectX::XMFLOAT3 position{}, right{}, up{};
		DirectX::XMFLOAT4X4 view{}, proj{};              // XMFLOAT4X4, чтобы не мучиться с выравниванием

		void Update(float aspect)
		{
			using namespace DirectX;
			float cp = cosf(pitch);
			XMVECTOR eye = XMVectorSet(target.x + radius * cp * sinf(yaw),
				target.y + radius * sinf(pitch),
				target.z - radius * cp * cosf(yaw), 1.0f);
			XMStoreFloat3(&position, eye);

			XMMATRIX v = XMMatrixLookAtLH(eye, XMLoadFloat3(&target), XMVectorSet(0, 1, 0, 0));
			XMStoreFloat4x4(&view, v);
			XMStoreFloat4x4(&proj, XMMatrixPerspectiveFovLH(XM_PIDIV4, aspect, 0.1f, 100.0f));

			right = { view._11, view._21, view._31 };
			up = { view._12, view._22, view._32 };
		}
	};
	DirectX::XMFLOAT3 m_modelHalf = { 0.5f, 0.5f, 0.5f };
	struct Material
	{
		DirectX::XMFLOAT4 tint = { 1, 1, 1, 1 };         // пока не используется
		float pulse = 0.0f;
		bool  glow = false;
		DirectX::XMFLOAT3 glowColor = { 1, 1, 1 };
		float glowSize = 1.0f;
		UINT textureId = 0;
		float metallic = 0.0f;
		float roughness = 0.5f;
	};

	struct Mesh
	{
		UINT indexCount;    // сколько индексов у объекта
		UINT firstIndex;    // с какого индекса в общем буфере он начинается
		INT  baseVertex;    // с какой вершины в общем буфере он начинается
	};
	Mesh m_cube = {};
	Mesh m_sphere = {};
	float m_angle = 0.0f;
	DirectX::XMFLOAT4X4 m_mvpCube;
	DirectX::XMFLOAT4X4 m_mvpSphere;

	//Sync Objects
	UINT m_frameIndex;
	HANDLE m_fenceEvent;
	Microsoft::WRL::ComPtr<ID3D12Fence> m_fence;
	UINT64 m_fenceValue;

	float m_yaw = 0.0f;
	float m_pitch = 0.2f;       // чуть сверху
	float m_radius = 4.0f;      // то же расстояние, что было (-4)
	bool m_dragging = false;
	POINT m_lastMouse = {};
	void CreateTextureWithMips(const UINT8* rgba, UINT w, UINT h, Microsoft::WRL::ComPtr<ID3D12Resource>& tex, Microsoft::WRL::ComPtr<ID3D12Resource>& upload,DXGI_FORMAT fmt = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);

	static const UINT TextureWidth = 256;
	static const UINT TextureHeight = 256;
	static const UINT TexturePixelSize = 4;

	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_srvHeap;
	Microsoft::WRL::ComPtr<ID3D12Resource> m_texture;

	struct SceneObject
	{
		int   meshId = 0;                                // 0 куб, 1 шар, 2 пол
		DirectX::XMFLOAT3 pos = { 0, 0, 0 };
		float scale = 1.0f;

		DirectX::XMFLOAT3 rot = { 0, 0, 0 };
		DirectX::XMFLOAT3 rotSpeed = { 0, 0, 0 };

		Material mat;

		bool  dynamic = false;
		float restitution = 0.6f;
		float friction = 0.15f;      // ?: чем больше, тем быстрее тормозит
		bool  asleep = false;
		float sleepTimer = 0.0f;
		DirectX::XMFLOAT3 vel = { 0, 0, 0 };

		DirectX::XMFLOAT4X4 mvp, world, lightMvp;
	};

	static constexpr DXGI_FORMAT HdrFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

	Microsoft::WRL::ComPtr<ID3D12Resource>        m_hdrResolved;        // обычная (не MSAA) HDR-текстура
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap>  m_hdrSrvHeap;         // 1 SRV на m_hdrResolved
	Microsoft::WRL::ComPtr<ID3D12RootSignature>   m_tonemapRoot;
	Microsoft::WRL::ComPtr<ID3D12PipelineState>   m_pipelineStateTonemap;

	static const UINT BloomLevels = 4;
	struct PostCB { float texel[2]; float dir[2]; float threshold, knee, intensity, exposure; };

	Microsoft::WRL::ComPtr<ID3D12Resource>       m_bloomA[BloomLevels], m_bloomB[BloomLevels];
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_bloomRtvHeap, m_postSrvHeap;
	UINT m_bloomW[BloomLevels], m_bloomH[BloomLevels];
	Microsoft::WRL::ComPtr<ID3D12RootSignature>  m_postRoot;   // m_tonemapRoot уже есть
	Microsoft::WRL::ComPtr<ID3D12PipelineState>  m_psoBright, m_psoBlur, m_psoCopy;

	SceneObject& AddObject(int mesh, DirectX::XMFLOAT3 pos, float scale);

	DirLight m_sun;
	Camera   m_cam;
	Mesh m_model = {};
	static const UINT MsaaSamples = 4;

	Microsoft::WRL::ComPtr<ID3D12Resource>       m_msaaRT;
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_msaaRtvHeap;
	const Mesh& MeshOf(int id) const { return id == 0 ? m_cube : id == 1 ? m_sphere : id == 2 ? m_floor : m_model; }
	Mesh LoadObj(const std::wstring& path, std::vector<Vertex>& verts, std::vector<UINT32>& idx);
	Microsoft::WRL::ComPtr<ID3D12Resource>       m_shadowMap;
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_shadowDsvHeap;
	Microsoft::WRL::ComPtr<ID3D12PipelineState>  m_pipelineStateShadow;
	D3D12_VIEWPORT m_shadowViewport;
	D3D12_RECT     m_shadowScissor;
	bool m_spaceWas = false;
	// в классе:
	std::vector<SceneObject> m_objects;
	decltype(m_cube) m_floor;   // тот же тип, что у m_cube и m_sphere
	static const UINT ShadowMapSize = 2048;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> m_pipelineStateSky;
	DirectX::XMFLOAT4X4 m_invViewProj;
	std::chrono::steady_clock::time_point m_lastTime;
	bool  m_timeInit = false;
	float m_physAccum = 0.0f;
	std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> m_mrMaps;
	std::vector<UINT8> GetTextureData();
	void LoadPipeline();
	void LoadAssets();
	void PopulateCommandList();
	void WaitforPreviousFrame();
	//SSAO
	struct SsaoCB
	{
		DirectX::XMFLOAT4 viewRight, viewUp, viewFwd;   // xyz: оси камеры
		DirectX::XMFLOAT4 proj;                         // x=proj11, y=proj22, z=radius, w=bias
		DirectX::XMFLOAT4 screen;                       // x=w, y=h
		DirectX::XMFLOAT4 kernel[16];
	};

	Microsoft::WRL::ComPtr<ID3D12Resource> m_gbuffer, m_ssaoDepth, m_ssaoRaw, m_ssaoBlur, m_ssaoCB;
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_ssaoRtvHeap, m_ssaoDsvHeap, m_ssaoSrvHeap;
	Microsoft::WRL::ComPtr<ID3D12RootSignature> m_ssaoRoot;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> m_pipelineStatePrepass, m_psoSsao, m_psoSsaoBlur;
	SsaoCB* m_ssaoCBMapped = nullptr;
	float m_ssaoRadius = 0.5f, m_ssaoBias = 0.03f;
	void CreateSsaoResources();
};