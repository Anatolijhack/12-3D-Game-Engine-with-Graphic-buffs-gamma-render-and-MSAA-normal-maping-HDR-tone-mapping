#include "Game3.h"
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#include <d3d12.h>
#include "d3dx12.h"
#include <d3dcompiler.h>
#include <wrl.h>
#include "Window.h"
#include <stdexcept>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <map>
#include <tuple>
#include <cfloat>
#include <iostream>
static std::vector<UINT8> Downsample(const UINT8* src, UINT w, UINT h, UINT& outW, UINT& outH)
{
	outW = (std::max)(1u, w / 2);
	outH = (std::max)(1u, h / 2);
	std::vector<UINT8> dst(outW * outH * 4);

	for (UINT y = 0; y < outH; ++y)
		for (UINT x = 0; x < outW; ++x)
			for (UINT c = 0; c < 4; ++c)
			{
				UINT sum = 0;
				for (UINT dy = 0; dy < 2; ++dy)
					for (UINT dx = 0; dx < 2; ++dx)
					{
						UINT sx = (std::min)(x * 2 + dx, w - 1);    // для нечётных размеров не выходим за край
						UINT sy = (std::min)(y * 2 + dy, h - 1);
						sum += src[(sy * w + sx) * 4 + c];
					}
				dst[(y * outW + x) * 4 + c] = (UINT8)((sum + 2) / 4);
			}
	return dst;
}

// создаёт текстуру со всей цепочкой уровней и записывает копирование в список команд
void Game3::CreateTextureWithMips(const UINT8* rgba, UINT w, UINT h,
	Microsoft::WRL::ComPtr<ID3D12Resource>& tex, Microsoft::WRL::ComPtr<ID3D12Resource>& upload, DXGI_FORMAT fmt)
{
	// 1. цепочка уровней на процессоре
	std::vector<std::vector<UINT8>> levels;
	std::vector<UINT> lw, lh;
	levels.push_back(std::vector<UINT8>(rgba, rgba + (size_t)w * h * 4));
	lw.push_back(w);
	lh.push_back(h);
	while (lw.back() > 1 || lh.back() > 1)
	{
		UINT nw, nh;
		std::vector<UINT8> next = Downsample(levels.back().data(), lw.back(), lh.back(), nw, nh);
		levels.push_back(std::move(next));
		lw.push_back(nw);
		lh.push_back(nh);
	}
	const UINT mips = (UINT)levels.size();

	// 2. ресурс с нужным числом уровней
	D3D12_RESOURCE_DESC desc = {};
	desc.MipLevels = (UINT16)mips;
	desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	desc.Width = w;
	desc.Height = h;
	desc.DepthOrArraySize = 1;
	desc.SampleDesc.Count = 1;
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;

	CD3DX12_HEAP_PROPERTIES defProps(D3D12_HEAP_TYPE_DEFAULT);
	my_device->CreateCommittedResource(&defProps, D3D12_HEAP_FLAG_NONE, &desc,
		D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&tex));

	// 3. upload-буфер на все уровни сразу
	const UINT64 uploadSize = GetRequiredIntermediateSize(tex.Get(), 0, mips);
	CD3DX12_HEAP_PROPERTIES upProps(D3D12_HEAP_TYPE_UPLOAD);
	CD3DX12_RESOURCE_DESC upDesc = CD3DX12_RESOURCE_DESC::Buffer(uploadSize);
	my_device->CreateCommittedResource(&upProps, D3D12_HEAP_FLAG_NONE, &upDesc,
		D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload));

	// 4. по одному описанию данных на каждый уровень
	std::vector<D3D12_SUBRESOURCE_DATA> subs(mips);
	for (UINT i = 0; i < mips; ++i)
	{
		subs[i].pData = levels[i].data();
		subs[i].RowPitch = lw[i] * 4;
		subs[i].SlicePitch = subs[i].RowPitch * lh[i];
	}
	UpdateSubresources(m_commandList.Get(), tex.Get(), upload.Get(), 0, 0, mips, subs.data());

	CD3DX12_RESOURCE_BARRIER barrier = CD3DX12_RESOURCE_BARRIER::Transition(tex.Get(),
		D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	m_commandList->ResourceBarrier(1, &barrier);
}
//UINT Game3::LoadTextureFile(const std::wstring& path,
//	std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& keepAlive)
//{
//	std::wcout << L"Loading texture: " << path << std::endl;
//
//	if (m_textureCount >= MaxTextures)
//		throw std::runtime_error("too many textures");
//
//	FILE* f = nullptr;
//
//	errno_t err = _wfopen_s(&f, path.c_str(), L"rb");
//
//	if (err != 0 || !f)
//	{
//		std::wcerr << L"Cannot open texture: " << path << std::endl;
//		std::cerr << "errno: " << err << std::endl;
//
//		throw std::runtime_error("texture file not found");
//	}
//
//	int w = 0, h = 0, channels = 0;
//
//	unsigned char* pixels =
//		stbi_load_from_file(f, &w, &h, &channels, 4);
//
//	fclose(f);
//
//	if (!pixels)
//	{
//		std::cerr << "STB error: "
//			<< stbi_failure_reason() << std::endl;
//
//		throw std::runtime_error("texture decode failed");
//	}
//
//	std::cout << "Texture loaded: "
//		<< w << "x" << h
//		<< ", channels: " << channels << std::endl;
//
//	D3D12_RESOURCE_DESC desc = {};
//	desc.MipLevels = 1;
//	desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
//	desc.Width = w;
//	desc.Height = h;
//	desc.DepthOrArraySize = 1;
//	desc.SampleDesc.Count = 1;
//	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
//
//	Microsoft::WRL::ComPtr<ID3D12Resource> tex, upload;
//	CD3DX12_HEAP_PROPERTIES defProps(D3D12_HEAP_TYPE_DEFAULT);
//	my_device->CreateCommittedResource(&defProps, D3D12_HEAP_FLAG_NONE, &desc,
//		D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&tex));
//
//	const UINT64 uploadSize = GetRequiredIntermediateSize(tex.Get(), 0, 1);
//	CD3DX12_HEAP_PROPERTIES upProps(D3D12_HEAP_TYPE_UPLOAD);
//	CD3DX12_RESOURCE_DESC upDesc = CD3DX12_RESOURCE_DESC::Buffer(uploadSize);
//	my_device->CreateCommittedResource(&upProps, D3D12_HEAP_FLAG_NONE, &upDesc,
//		D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload));
//
//	D3D12_SUBRESOURCE_DATA data = {};
//	data.pData = pixels;
//	data.RowPitch = w * 4;
//	data.SlicePitch = data.RowPitch * h;
//	UpdateSubresources(m_commandList.Get(), tex.Get(), upload.Get(), 0, 0, 1, &data);
//	stbi_image_free(pixels);       // UpdateSubresources уже скопировал пиксели в upload-буфер
//
//	CD3DX12_RESOURCE_BARRIER barrier = CD3DX12_RESOURCE_BARRIER::Transition(tex.Get(),
//		D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
//	m_commandList->ResourceBarrier(1, &barrier);
//
//	// куча устроена парами: слот 2k = текстура, слот 2k+1 = карта теней (таблица из двух дескрипторов: t0 и t1)
//	const UINT k = m_textureCount;
//
//	D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
//	srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
//	srv.Format = desc.Format;
//	srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
//	srv.Texture2D.MipLevels = 1;
//	CD3DX12_CPU_DESCRIPTOR_HANDLE texSlot(m_srvHeap->GetCPUDescriptorHandleForHeapStart(), 2 * k, m_srvInc);
//	my_device->CreateShaderResourceView(tex.Get(), &srv, texSlot);
//
//	D3D12_SHADER_RESOURCE_VIEW_DESC sv = {};
//	sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
//	sv.Format = DXGI_FORMAT_R32_FLOAT;
//	sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
//	sv.Texture2D.MipLevels = 1;
//	CD3DX12_CPU_DESCRIPTOR_HANDLE shadowSlot(m_srvHeap->GetCPUDescriptorHandleForHeapStart(), 2 * k + 1, m_srvInc);
//	my_device->CreateShaderResourceView(m_shadowMap.Get(), &sv, shadowSlot);
//
//	m_textures.push_back(tex);
//	keepAlive.push_back(upload);       // upload-буфер должен дожить до WaitforPreviousFrame()
//	return m_textureCount++;
//}
UINT Game3::LoadTextureFile(const std::wstring& path,
	std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& keepAlive,const std::wstring& mrPath)
{
	if (m_textureCount >= MaxTextures) throw std::runtime_error("too many textures");

	FILE* f = nullptr;
	_wfopen_s(&f, path.c_str(), L"rb");
	if (!f) throw std::runtime_error("texture file not found");
	int w = 0, h = 0, channels = 0;
	unsigned char* pixels = stbi_load_from_file(f, &w, &h, &channels, 4);   // всегда RGBA
	fclose(f);
	if (!pixels) throw std::runtime_error("texture decode failed");

	Microsoft::WRL::ComPtr<ID3D12Resource> tex, upload;
	CreateTextureWithMips(pixels, w, h, tex, upload);
	stbi_image_free(pixels);       // уровни уже скопированы в upload-буфер

	// куча устроена парами: слот 2k = текстура, слот 2k+1 = карта теней
	const UINT k = m_textureCount;

	D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
	srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srv.Texture2D.MipLevels = (UINT)-1;                      // все уровни, сколько есть у ресурса
	CD3DX12_CPU_DESCRIPTOR_HANDLE texSlot(
		m_srvHeap->GetCPUDescriptorHandleForHeapStart(),
		4 * k,
		m_srvInc);

	my_device->CreateShaderResourceView(tex.Get(), &srv, texSlot);

	D3D12_SHADER_RESOURCE_VIEW_DESC sv = {};
	sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	sv.Format = DXGI_FORMAT_R32_FLOAT;
	sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	sv.Texture2D.MipLevels = 1;
	CD3DX12_CPU_DESCRIPTOR_HANDLE shadowSlot(m_srvHeap->GetCPUDescriptorHandleForHeapStart(), 4 * k + 1, m_srvInc);
	my_device->CreateShaderResourceView(m_shadowMap.Get(), &sv, shadowSlot);

	m_textures.push_back(tex);
	keepAlive.push_back(upload);
	{
		std::vector<UINT8> flat(4 * 4 * 4);
		for (size_t i = 0; i < flat.size(); i += 4) { flat[i] = 128; flat[i + 1] = 128; flat[i + 2] = 255; flat[i + 3] = 255; }
		SetNormalSlot(k, flat.data(), 4, 4, keepAlive);
	}

	if (!mrPath.empty())
	{
		FILE* mrFile = nullptr;
		_wfopen_s(&mrFile, mrPath.c_str(), L"rb");

		if (!mrFile)
			throw std::runtime_error("MR texture file not found");

		int mrW = 0, mrH = 0, mrChannels = 0;

		unsigned char* mrPixels =
			stbi_load_from_file(mrFile, &mrW, &mrH, &mrChannels, 4);

		fclose(mrFile);

		if (!mrPixels)
			throw std::runtime_error("MR texture decode failed");

		SetMRSlot(k, mrPixels, mrW, mrH, keepAlive);

		stbi_image_free(mrPixels);
	}
	else
	{
		std::vector<UINT8> white(4 * 4 * 4, 255);
		SetMRSlot(k, white.data(), 4, 4, keepAlive);
	}

	return m_textureCount++;
}
Game3::Game3(UINT width, UINT height, std::wstring name) : IDX(width, height, name), m_frameIndex(0),
m_viewport(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)), m_scissorRect(0, 0, static_cast<LONG>(width), static_cast<LONG>(height)),
m_rtvDescriptorHeapSize(0)
{
}
static float Rnd(float a, float b)
{
	return a + (b - a) * (rand() / (float)RAND_MAX);
}

// квадрат, всегда повёрнутый к камере (billboard): углы смещаются вдоль «право» и «вверх» камеры
void Game3::AddBillboard(std::vector<Vertex>& v, DirectX::XMFLOAT3 c, float size, DirectX::XMFLOAT4 col)
{
	auto P = [&](float sx, float sy) -> DirectX::XMFLOAT3
		{
			return { c.x + (m_cam.right.x * sx + m_cam.up.x * sy) * size,
					 c.y + (m_cam.right.y * sx + m_cam.up.y * sy) * size,
					 c.z + (m_cam.right.z * sx + m_cam.up.z * sy) * size };
		};
	v.push_back({ P(-1,  1), col, {0.0f, 0.0f} });
	v.push_back({ P(1,  1), col, {1.0f, 0.0f} });
	v.push_back({ P(1, -1), col, {1.0f, 1.0f} });
	v.push_back({ P(-1,  1), col, {0.0f, 0.0f} });
	v.push_back({ P(1, -1), col, {1.0f, 1.0f} });
	v.push_back({ P(-1, -1), col, {0.0f, 1.0f} });
}

void Game3::UpdateEffects(float dt)
{
	std::vector<Vertex> fx;

	// ореолы вокруг объектов: центры те же, что в Translation в OnUpdate
	float pul = 1.0f + 0.12f * sinf(m_time * 4.0f);
	for (const SceneObject& o : m_objects)
		if (o.mat.glow)
			AddBillboard(fx, o.pos, o.mat.glowSize * pul,
				{ o.mat.glowColor.x, o.mat.glowColor.y, o.mat.glowColor.z, 1.0f });

	for (int i = 0; i < m_lightMapped->count; ++i)
	{
		const PointLight& L = m_lightMapped->lights[i];
		AddBillboard(fx, L.pos, 0.15f, { L.color.x, L.color.y, L.color.z, 1.0f });
	}
	// рождение частиц между объектами
	m_spawnAccum += 120.0f * dt;                      // 120 штук в секунду
	while (m_spawnAccum >= 1.0f && m_particles.size() < MaxParticles)
	{
		m_spawnAccum -= 1.0f;
		Particle3D p;
		p.pos = { Rnd(-0.1f, 0.1f), -0.5f, Rnd(-0.1f, 0.1f) };
		p.vel = { Rnd(-0.15f, 0.15f), Rnd(0.4f, 0.9f), Rnd(-0.15f, 0.15f) };
		p.maxLife = p.life = Rnd(0.8f, 1.6f);
		p.size = Rnd(0.04f, 0.09f);
		m_particles.push_back(p);
	}
	if (m_spawnAccum > 1.0f) m_spawnAccum = 0.0f;

	// движение и смерть
	for (size_t i = 0; i < m_particles.size(); )
	{
		Particle3D& p = m_particles[i];
		p.life -= dt;
		if (p.life <= 0.0f)
		{
			p = m_particles.back();
			m_particles.pop_back();
			continue;
		}
		p.pos.x += p.vel.x * dt;
		p.pos.y += p.vel.y * dt;
		p.pos.z += p.vel.z * dt;
		++i;
	}

	// вершины частиц: размер и яркость падают к концу жизни
	for (const Particle3D& p : m_particles)
	{
		float t = p.life / p.maxLife;
		AddBillboard(fx, p.pos, p.size * (0.4f + 0.6f * t), { 1.0f, 0.2f + 0.6f * t, 0.1f * t, t });
	}

	if (fx.size() > MaxFxQuads * 6) fx.resize(MaxFxQuads * 6);
	memcpy(m_fxMapped, fx.data(), fx.size() * sizeof(Vertex));
	m_fxVertexCount = (UINT)fx.size();
}
void Game3::OnInit()
{
	LoadPipeline();
	LoadAssets();
}

void Game3::StepPhysics(float dt)
{
	const float gravity = -9.8f;
	const float floorY = -1.0f;
	const float meshRadius = 0.6f;

	auto radiusOf = [&](const SceneObject& o) { return meshRadius * o.scale; };
	auto invMassOf = [&](const SceneObject& o)
		{
			if (!o.dynamic) return 0.0f;               // статичный = бесконечная масса
			return 1.0f / (o.scale * o.scale * o.scale);
		};
	auto boxRotation = [&](const SceneObject& o)
		{
			return DirectX::XMMatrixRotationY(o.rot.y)
				* DirectX::XMMatrixRotationX(o.rot.x)
				* DirectX::XMMatrixRotationZ(o.rot.z);
		};

	// шар s против куба box (куб считается неподвижным)
	auto collideSphereBox = [&](SceneObject& s, const SceneObject& box, DirectX::XMFLOAT3 h)
		{
			using namespace DirectX;

			const float r = radiusOf(s);

			XMMATRIX R = boxRotation(box);
			XMMATRIX Rt = XMMatrixTranspose(R);

			// центр шара в локальных координатах куба
			XMVECTOR rel = XMVectorSet(s.pos.x - box.pos.x, s.pos.y - box.pos.y, s.pos.z - box.pos.z, 0.0f);
			XMFLOAT3 l;
			XMStoreFloat3(&l, XMVector3TransformNormal(rel, Rt));

			// ближайшая к центру шара точка на коробке
			XMFLOAT3 q = { std::clamp(l.x, -h.x, h.x), std::clamp(l.y, -h.y, h.y), std::clamp(l.z, -h.z, h.z) };
			XMFLOAT3 d = { l.x - q.x, l.y - q.y, l.z - q.z };
			float dist2 = d.x * d.x + d.y * d.y + d.z * d.z;
			if (dist2 >= r * r) return;

			XMFLOAT3 nLocal;
			float penetration;
			if (dist2 > 1e-8f)
			{
				float dist = sqrtf(dist2);
				nLocal = { d.x / dist, d.y / dist, d.z / dist };
				penetration = r - dist;
			}
			else
			{
				// центр шара внутри коробки: выталкиваем через ближайшую грань
				float px = h.x - fabsf(l.x), py = h.y - fabsf(l.y), pz = h.z - fabsf(l.z);
				if (px <= py && px <= pz) { nLocal = { l.x >= 0 ? 1.0f : -1.0f, 0.0f, 0.0f }; penetration = px + r; }
				else if (py <= pz) { nLocal = { 0.0f, l.y >= 0 ? 1.0f : -1.0f, 0.0f }; penetration = py + r; }
				else { nLocal = { 0.0f, 0.0f, l.z >= 0 ? 1.0f : -1.0f }; penetration = pz + r; }
			}

			// нормаль обратно в мировые координаты
			XMFLOAT3 n;
			XMStoreFloat3(&n, XMVector3TransformNormal(XMLoadFloat3(&nLocal), R));

			const float vn = s.vel.x * n.x + s.vel.y * n.y + s.vel.z * n.z;
			if (vn < 0.0f)
			{
				const float e = (vn < -0.5f) ? s.restitution : 0.0f;
				s.vel.x -= (1.0f + e) * vn * n.x;
				s.vel.y -= (1.0f + e) * vn * n.y;
				s.vel.z -= (1.0f + e) * vn * n.z;
			}

			s.pos.x += n.x * penetration;
			s.pos.y += n.y * penetration;
			s.pos.z += n.z * penetration;
		};

	const float wall = 8.0f;

	for (SceneObject& o : m_objects)
	{
		if (!o.dynamic || o.asleep) continue;
		

		o.vel.y += gravity * dt;
		o.pos.x += o.vel.x * dt;
		o.pos.y += o.vel.y * dt;
		o.pos.z += o.vel.z * dt;

		const float r = radiusOf(o);

		if (o.pos.y - r < floorY)
		{
			o.pos.y = floorY + r;

			const float vyIn = o.vel.y;
			if (o.vel.y < 0.0f) o.vel.y = -o.vel.y * o.restitution;
			if (fabsf(o.vel.y) < 0.5f) o.vel.y = 0.0f;

			// нормальный импульс на единицу массы: удар + опора.
			// Для лежащего шара он равен g*dt.
			const float jn = (vyIn < 0.0f)
				? -vyIn * (o.vel.y > 0.0f ? 1.0f + o.restitution : 1.0f)
				: 0.0f;

			// трение Кулона: гасим не больше, чем μ * jn
			const float sp = sqrtf(o.vel.x * o.vel.x + o.vel.z * o.vel.z);
			const float dv = o.friction * jn;
			if (sp <= dv) { o.vel.x = 0.0f; o.vel.z = 0.0f; }
			else { const float k = (sp - dv) / sp; o.vel.x *= k; o.vel.z *= k; }
		}

		auto bounce = [&](float& p, float& v, float lo, float hi)
			{
				if (p < lo) { p = lo; if (v < 0.0f) v = -v * o.restitution; }
				if (p > hi) { p = hi; if (v > 0.0f) v = -v * o.restitution; }
			};
		bounce(o.pos.x, o.vel.x, -wall + r, wall - r);
		bounce(o.pos.z, o.vel.z, -wall + r, wall - r);
	}

	// ---- 2. шар-шар (несколько итераций стабилизируют контакты) ----
	for (int iter = 0; iter < 4; ++iter)
	{
		for (size_t i = 0; i < m_objects.size(); ++i)
		{
			SceneObject& a = m_objects[i];
			if (a.meshId != 1) continue;

			for (size_t j = i + 1; j < m_objects.size(); ++j)
			{
				SceneObject& b = m_objects[j];
				if (b.meshId != 1) continue;

				const float ia = invMassOf(a), ib = invMassOf(b);
				if (ia + ib == 0.0f) continue;     // оба статичны
				if (a.asleep && b.asleep) continue;

				float dx = b.pos.x - a.pos.x;
				float dy = b.pos.y - a.pos.y;
				float dz = b.pos.z - a.pos.z;
				const float rSum = radiusOf(a) + radiusOf(b);
				float dist2 = dx * dx + dy * dy + dz * dz;
				if (dist2 >= rSum * rSum) continue; // не касаются

				float dist = sqrtf(dist2);
				float nx, ny, nz;
				if (dist > 1e-5f) { nx = dx / dist; ny = dy / dist; nz = dz / dist; }
				else { nx = 0; ny = 1; nz = 0; dist = 0; }  // центры совпали

				// импульс: только если сближаются
				const float vn = (b.vel.x - a.vel.x) * nx
					+ (b.vel.y - a.vel.y) * ny
					+ (b.vel.z - a.vel.z) * nz;
				if (a.asleep != b.asleep && vn < -0.05f)
				{
					a.asleep = b.asleep = false;
					a.sleepTimer = b.sleepTimer = 0.0f;
				}
				if (vn < 0.0f)
				{
					const float e = (std::min)(a.restitution, b.restitution);
					const float jImp = -(1.0f + e) * vn / (ia + ib);
					a.vel.x -= jImp * ia * nx;  a.vel.y -= jImp * ia * ny;  a.vel.z -= jImp * ia * nz;
					b.vel.x += jImp * ib * nx;  b.vel.y += jImp * ib * ny;  b.vel.z += jImp * ib * nz;
				}

				// раздвинуть пропорционально обратным массам
				const float slop = 0.01f, percent = 0.8f;
				const float depth = rSum - dist;
				const float corr = (std::max)(depth - slop, 0.0f) / (ia + ib) * percent;
				a.pos.x -= nx * corr * ia;  a.pos.y -= ny * corr * ia;  a.pos.z -= nz * corr * ia;
				b.pos.x += nx * corr * ib;  b.pos.y += ny * corr * ib;  b.pos.z += nz * corr * ib;
			}
		}

		for (SceneObject& s : m_objects)
		{
			if (s.meshId != 1 || !s.dynamic) continue;
			if (s.meshId != 1 || !s.dynamic || s.asleep) continue;
			for (const SceneObject& b : m_objects)
			{
				if (b.meshId == 0)
					collideSphereBox(s, b, { 0.5f * b.scale, 0.5f * b.scale, 0.5f * b.scale });
				else if (b.meshId == 3)
					collideSphereBox(s, b, { m_modelHalf.x * b.scale, m_modelHalf.y * b.scale, m_modelHalf.z * b.scale });
			}
		}
	}

	// ---- 3. после раздвижения шар мог уйти в пол: подтянуть обратно ----
	for (SceneObject& o : m_objects)
	{
		if (!o.dynamic) continue;
		const float r = radiusOf(o);
		if (o.pos.y - r < floorY) o.pos.y = floorY + r;
	}

	// ---- 4. качение: вращение следует за движением ----
	for (SceneObject& o : m_objects)
	{
		if (!o.dynamic || o.meshId != 1) continue;

		const float r = radiusOf(o);
		const bool onGround = (o.pos.y - r) < floorY + 0.02f;
		if (!onGround) continue;                    // в полёте шар не катится

		// ω = up × v / r  =>  ωx = vz / r,  ωz = -vx / r
		o.rot.x += (o.vel.z / r) * dt;
		o.rot.z -= (o.vel.x / r) * dt;
	}

	// ---- 5. sleeping: шар на полу, который почти стоит, засыпает----
		const float sleepSpeed2 = 0.2f * 0.2f;   // порог скорости, м/с
	const float sleepTime = 0.5f;          // сколько секунд держать порог

	for (SceneObject& o : m_objects)
	{
		if (!o.dynamic || o.meshId != 1 || o.asleep) continue;

		const float r = radiusOf(o);
		const bool onGround = (o.pos.y - r) < floorY + 0.02f;
		const float v2 = o.vel.x * o.vel.x + o.vel.y * o.vel.y + o.vel.z * o.vel.z;

		if (onGround && v2 < sleepSpeed2) o.sleepTimer += dt;
		else o.sleepTimer = 0.0f;
		
		if (o.sleepTimer > sleepTime)
		{
			o.asleep = true;
			o.vel = { 0.0f, 0.0f, 0.0f };
		}
	}
}
void Game3::OnMouseWheel(float delta)
{
	m_cam.radius = std::clamp(m_cam.radius - delta * 0.4f, 1.5f, 15.0f);
}
Game3::SceneObject& Game3::AddObject(int mesh, DirectX::XMFLOAT3 pos, float scale)
{
	SceneObject o;
	o.meshId = mesh; o.pos = pos; o.scale = scale;
	m_objects.push_back(o);
	return m_objects.back();
}
void Game3::OnUpdate()
{
	using namespace DirectX;
	using clock = std::chrono::steady_clock;
	auto now = clock::now();
	if (!m_timeInit) { m_lastTime = now; m_timeInit = true; }
	float frameTime = std::chrono::duration<float>(now - m_lastTime).count();
	m_lastTime = now;
	frameTime = (std::min)(frameTime, 0.1f);   // защита: после паузы не делать сотни шагов
	const float dt = frameTime;              // реальное время кадра
	m_time += dt;

	// --- лампы ---
	m_lightMapped->ambient = { 0.08f, 0.08f, 0.1f, 1.0f };
	m_lightMapped->count = 3;
	float t = m_time;
	m_lightMapped->lights[0] = { { 2.0f * cosf(t),         0.5f, 2.0f * sinf(t)         }, 5.0f, { 1.0f, 0.1f, 0.1f }, 2.0f };
	m_lightMapped->lights[1] = { { 2.0f * cosf(t + 2.09f), 0.5f, 2.0f * sinf(t + 2.09f) }, 5.0f, { 0.1f, 1.0f, 0.1f }, 2.0f };
	m_lightMapped->lights[2] = { { 2.0f * cosf(t + 4.19f), 0.5f, 2.0f * sinf(t + 4.19f) }, 5.0f, { 0.2f, 0.4f, 1.0f }, 2.0f };

	// --- ввод ---
	bool focused = (GetForegroundWindow() == Window::GetHwnd());
	bool down = focused && (GetAsyncKeyState(VK_LBUTTON) & 0x8000);
	POINT pt;
	GetCursorPos(&pt);
	if (down)
	{
		if (m_dragging)
		{
			m_cam.yaw -= (pt.x - m_lastMouse.x) * 0.005f;
			m_cam.pitch += (pt.y - m_lastMouse.y) * 0.005f;
			m_cam.pitch = std::clamp(m_cam.pitch, -1.5f, 1.5f);
		}
		m_dragging = true;
	}
	else m_dragging = false;
	m_lastMouse = pt;

	if (focused)
	{
		if (GetAsyncKeyState(VK_UP) & 0x8000)   m_cam.radius -= 0.05f;
		if (GetAsyncKeyState(VK_DOWN) & 0x8000) m_cam.radius += 0.05f;
		m_cam.radius = std::clamp(m_cam.radius, 1.5f, 15.0f);
	}

	// --- камера ---
	m_cam.Update((float)m_weight / (float)m_height);
	m_ssaoCBMapped->viewRight = { m_cam.right.x, m_cam.right.y, m_cam.right.z, 0 };
	m_ssaoCBMapped->viewUp = { m_cam.up.x, m_cam.up.y, m_cam.up.z, 0 };
	m_ssaoCBMapped->viewFwd = { m_cam.view._13, m_cam.view._23, m_cam.view._33, 0 };
	m_ssaoCBMapped->proj = { m_cam.proj._11, m_cam.proj._22, m_ssaoRadius, m_ssaoBias };
	XMMATRIX view = XMLoadFloat4x4(&m_cam.view);
	XMMATRIX proj = XMLoadFloat4x4(&m_cam.proj);

	m_constants.camPos = { m_cam.position.x, m_cam.position.y, m_cam.position.z, 1.0f };
	XMStoreFloat4x4(&m_viewProj, XMMatrixTranspose(view * proj));
	XMStoreFloat4x4(&m_invViewProj, XMMatrixTranspose(XMMatrixInverse(nullptr, view * proj)));

	// --- физика и вращение ---
	bool space = (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;   // без focused
	if (space && !m_spaceWas)
	{
		OutputDebugStringA("SPAWN\n");
		auto& o = AddObject(1, { Rnd(-2.0f, 2.0f), 2.0f, Rnd(-2.0f, 2.0f) }, Rnd(0.4f, 1.0f));
		o.dynamic = true;
		o.restitution = Rnd(0.3f, 0.8f);
		o.vel = { Rnd(-1.0f, 1.0f), 0.0f, Rnd(-1.0f, 1.0f) };
	}
	m_spaceWas = space;
	const float fixedDt = 1.0f / 60.0f;
	m_physAccum += dt;
	while (m_physAccum >= fixedDt)
	{
		StepPhysics(fixedDt);
		m_physAccum -= fixedDt;
	}
	for (SceneObject& o : m_objects)
	{
		o.rot.x += o.rotSpeed.x * dt;
		o.rot.y += o.rotSpeed.y * dt;
		o.rot.z += o.rotSpeed.z * dt;
	}

	// --- солнце ---
	XMVECTOR ldir = XMVector3Normalize(XMLoadFloat3(&m_sun.dir));
	XMVECTOR lpos = XMVectorScale(ldir, -m_sun.distance);
	XMMATRIX lview = XMMatrixLookAtLH(lpos, XMVectorZero(), XMVectorSet(0, 1, 0, 0));
	XMMATRIX lproj = XMMatrixOrthographicLH(24.0f, 24.0f, 1.0f, 60.0f);
	XMStoreFloat4x4(&m_lightMapped->lightVP, XMMatrixTranspose(lview * lproj));
	m_constants.lightDir = { m_sun.dir.x, m_sun.dir.y, m_sun.dir.z, 0.0f };

	// --- матрицы объектов ---
	for (SceneObject& o : m_objects)
	{
		XMMATRIX model = XMMatrixScaling(o.scale, o.scale, o.scale)
			* XMMatrixRotationY(o.rot.y)
			* XMMatrixRotationX(o.rot.x)
			* XMMatrixRotationZ(o.rot.z)
			* XMMatrixTranslation(o.pos.x, o.pos.y, o.pos.z);

		XMStoreFloat4x4(&o.mvp, XMMatrixTranspose(model * view * proj));
		XMStoreFloat4x4(&o.world, XMMatrixTranspose(model));
		XMStoreFloat4x4(&o.lightMvp, XMMatrixTranspose(model * lview * lproj));
	}

	UpdateEffects(dt);
}

void Game3::OnRender()
{
	PopulateCommandList();

	ID3D12CommandList* ppCommandLists[] = { m_commandList.Get() };
	m_commandQueue->ExecuteCommandLists(_countof(ppCommandLists), ppCommandLists);

	m_swapChain->Present(1, 0);

	WaitforPreviousFrame();
}

void Game3::OnDestroy()
{
	WaitforPreviousFrame();
	CloseHandle(m_fenceEvent);
}



void Game3::LoadPipeline()
{
	UINT dxgiFactoryFlags = 0;

#if defined(_DEBUG)
	{
		Microsoft::WRL::ComPtr<ID3D12Debug> debugControler;
		if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debugControler))))
		{
			debugControler->EnableDebugLayer();
			dxgiFactoryFlags = DXGI_CREATE_FACTORY_DEBUG;
		}
	}
#endif

	Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
	CreateDXGIFactory2(dxgiFactoryFlags, IID_PPV_ARGS(&factory));

	if (m_useWarpAdapter)
	{
		Microsoft::WRL::ComPtr<IDXGIAdapter> warpAdapter;
		factory->EnumWarpAdapter(IID_PPV_ARGS(&warpAdapter));
		D3D12CreateDevice(warpAdapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&my_device));
	}
	else
	{
		Microsoft::WRL::ComPtr<IDXGIAdapter1> hardwarweAdapter;
		GetHardwareAdapter(factory.Get(), &hardwarweAdapter);
		D3D12CreateDevice(hardwarweAdapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&my_device));
	}
	//Command Queue
	D3D12_COMMAND_QUEUE_DESC queueDescriptor = {};
	queueDescriptor.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
	queueDescriptor.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
	my_device->CreateCommandQueue(&queueDescriptor, IID_PPV_ARGS(&m_commandQueue));

	//Swap Chain
	DXGI_SWAP_CHAIN_DESC1 swapChainDescriptor = {};
	swapChainDescriptor.BufferCount = FrameCount;
	swapChainDescriptor.Width = m_weight;
	swapChainDescriptor.Height = m_height;
	swapChainDescriptor.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	swapChainDescriptor.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	swapChainDescriptor.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	swapChainDescriptor.SampleDesc.Count = 1;

	Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain;
	factory->CreateSwapChainForHwnd(m_commandQueue.Get(), Window::GetHwnd(), &swapChainDescriptor,
		nullptr,
		nullptr,
		&swapChain);

	factory->MakeWindowAssociation(Window::GetHwnd(), DXGI_MWA_NO_ALT_ENTER);
	swapChain.As(&m_swapChain);

	m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();

	{
		D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDescriptor = {};
		rtvHeapDescriptor.NumDescriptors = FrameCount;
		rtvHeapDescriptor.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
		rtvHeapDescriptor.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
		my_device->CreateDescriptorHeap(&rtvHeapDescriptor, IID_PPV_ARGS(&m_rtvHeap));

		m_rtvDescriptorHeapSize = my_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

	}
	{
		CD3DX12_CPU_DESCRIPTOR_HANDLE rtvHandle(
			m_rtvHeap->GetCPUDescriptorHandleForHeapStart());

		D3D12_RENDER_TARGET_VIEW_DESC bv = {};
		bv.Format = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
		bv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
		bv.Texture2D.MipSlice = 0;
		bv.Texture2D.PlaneSlice = 0;

		for (UINT frame = 0; frame < FrameCount; frame++)
		{
			m_swapChain->GetBuffer(
				frame,
				IID_PPV_ARGS(&m_renderTargets[frame]));

			my_device->CreateRenderTargetView(
				m_renderTargets[frame].Get(),
				&bv,
				rtvHandle);

			rtvHandle.Offset(1, m_rtvDescriptorHeapSize);
		}
	}
	{
		D3D12_DESCRIPTOR_HEAP_DESC dsvHeapDesc = {};
		dsvHeapDesc.NumDescriptors = 1;
		dsvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
		my_device->CreateDescriptorHeap(&dsvHeapDesc, IID_PPV_ARGS(&m_dsvHeap));

		D3D12_CLEAR_VALUE clearValue = {};
		clearValue.Format = DXGI_FORMAT_D32_FLOAT;
		clearValue.DepthStencil.Depth = 1.0f;

		CD3DX12_HEAP_PROPERTIES depthHeapProps(D3D12_HEAP_TYPE_DEFAULT);
		CD3DX12_RESOURCE_DESC depthDesc = CD3DX12_RESOURCE_DESC::Tex2D(
			DXGI_FORMAT_D32_FLOAT, m_weight, m_height, 1, 1, MsaaSamples, 0,   // <-- сэмплы
			D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
		my_device->CreateCommittedResource(&depthHeapProps, D3D12_HEAP_FLAG_NONE, &depthDesc,
			D3D12_RESOURCE_STATE_DEPTH_WRITE, &clearValue, IID_PPV_ARGS(&m_depthBuffer));

		D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc = {};
		dsvDesc.Format = DXGI_FORMAT_D32_FLOAT;
		dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DMS;               // <-- MS
		my_device->CreateDepthStencilView(m_depthBuffer.Get(), &dsvDesc,
			m_dsvHeap->GetCPUDescriptorHandleForHeapStart());
	}
	{
		D3D12_CLEAR_VALUE cv = {};
		cv.Format = HdrFormat;
		cv.Color[0] = 0.01f; cv.Color[1] = 0.01f; cv.Color[2] = 0.01f; cv.Color[3] = 1.0f;   // линейный тёмный фон

		CD3DX12_HEAP_PROPERTIES hp(D3D12_HEAP_TYPE_DEFAULT);
		CD3DX12_RESOURCE_DESC rd = CD3DX12_RESOURCE_DESC::Tex2D(
			HdrFormat, m_weight, m_height, 1, 1, MsaaSamples, 0,
			D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
		my_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
			D3D12_RESOURCE_STATE_RENDER_TARGET, &cv, IID_PPV_ARGS(&m_msaaRT));

		D3D12_DESCRIPTOR_HEAP_DESC rh = {};
		rh.NumDescriptors = 1;
		rh.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
		my_device->CreateDescriptorHeap(&rh, IID_PPV_ARGS(&m_msaaRtvHeap));

		D3D12_RENDER_TARGET_VIEW_DESC rv = {};
		rv.Format = HdrFormat;
		rv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DMS;
		my_device->CreateRenderTargetView(m_msaaRT.Get(), &rv, m_msaaRtvHeap->GetCPUDescriptorHandleForHeapStart());
	}
	{
		CD3DX12_HEAP_PROPERTIES hp(D3D12_HEAP_TYPE_DEFAULT);
		CD3DX12_RESOURCE_DESC rd = CD3DX12_RESOURCE_DESC::Tex2D(
			HdrFormat, m_weight, m_height, 1, 1, 1, 0, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
		my_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
			D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&m_hdrResolved));

		D3D12_DESCRIPTOR_HEAP_DESC sh = {};
		sh.NumDescriptors = 1 + 2 * BloomLevels;
		sh.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
		sh.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
		my_device->CreateDescriptorHeap(&sh, IID_PPV_ARGS(&m_postSrvHeap));

		D3D12_DESCRIPTOR_HEAP_DESC rh = {};
		rh.NumDescriptors = 2 * BloomLevels;
		rh.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
		my_device->CreateDescriptorHeap(&rh, IID_PPV_ARGS(&m_bloomRtvHeap));

		const UINT sInc = my_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
		const UINT rInc = my_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

		D3D12_SHADER_RESOURCE_VIEW_DESC sv = {};
		sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		sv.Format = HdrFormat;
		sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		sv.Texture2D.MipLevels = 1;

		auto srvAt = [&](ID3D12Resource* r, UINT slot)
			{
				CD3DX12_CPU_DESCRIPTOR_HANDLE h(m_postSrvHeap->GetCPUDescriptorHandleForHeapStart(), slot, sInc);
				my_device->CreateShaderResourceView(r, &sv, h);
			};
		auto rtvAt = [&](ID3D12Resource* r, UINT slot)
			{
				CD3DX12_CPU_DESCRIPTOR_HANDLE h(m_bloomRtvHeap->GetCPUDescriptorHandleForHeapStart(), slot, rInc);
				my_device->CreateRenderTargetView(r, nullptr, h);
			};

		srvAt(m_hdrResolved.Get(), 0);

		for (UINT i = 0; i < BloomLevels; ++i)
		{
			m_bloomW[i] = (std::max)(1u, (UINT)(m_weight >> (i + 1)));
			m_bloomH[i] = (std::max)(1u, (UINT)(m_height >> (i + 1)));
			CD3DX12_RESOURCE_DESC bd = CD3DX12_RESOURCE_DESC::Tex2D(
				HdrFormat, m_bloomW[i], m_bloomH[i], 1, 1, 1, 0, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
			my_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd,
				D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&m_bloomA[i]));
			my_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd,
				D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&m_bloomB[i]));
			rtvAt(m_bloomA[i].Get(), i);
			rtvAt(m_bloomB[i].Get(), BloomLevels + i);
			srvAt(m_bloomA[i].Get(), 1 + i);
			srvAt(m_bloomB[i].Get(), 1 + BloomLevels + i);
		}
	}
	my_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&m_commandAllocator));
}

void Game3::LoadAssets()
{
	{
		// 1. Создаём Root Parameters
		CD3DX12_DESCRIPTOR_RANGE1 range[2];
		range[0].Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 4, 0, 0, D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE);
		range[1].Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 4, 0, D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE);   // t4

		CD3DX12_ROOT_PARAMETER1 rootParameters[4];
		rootParameters[0].InitAsConstants(48, 0, 0, D3D12_SHADER_VISIBILITY_ALL);
		rootParameters[1].InitAsDescriptorTable(1, &range[0], D3D12_SHADER_VISIBILITY_PIXEL);
		rootParameters[2].InitAsConstantBufferView(1, 0, D3D12_ROOT_DESCRIPTOR_FLAG_NONE,
			D3D12_SHADER_VISIBILITY_PIXEL);   // b1
		rootParameters[3].InitAsDescriptorTable(1, &range[1], D3D12_SHADER_VISIBILITY_PIXEL);


		D3D12_STATIC_SAMPLER_DESC samplers[2] = {};
		samplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		samplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		samplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		samplers[0].MipLODBias = 0;
		samplers[0].MaxAnisotropy = 1;
		samplers[0].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
		samplers[0].BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
		samplers[0].MinLOD = 0.0f;
		samplers[0].MaxLOD = D3D12_FLOAT32_MAX;
		samplers[0].ShaderRegister = 0;
		samplers[0].RegisterSpace = 0;
		samplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		samplers[0].Filter = D3D12_FILTER_ANISOTROPIC;
		samplers[0].MaxAnisotropy = 8;


		samplers[1] = samplers[0];
		samplers[1].Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
		samplers[1].AddressU = samplers[1].AddressV = samplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
		samplers[1].ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
		samplers[1].BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;   // за пределами карты: свет
		samplers[1].ShaderRegister = 1;
		// 2. Создаём описание Root Signature
		CD3DX12_VERSIONED_ROOT_SIGNATURE_DESC rootSignatureDescriptor;
		rootSignatureDescriptor.Init_1_1(_countof(rootParameters), rootParameters, 2, samplers,
			D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT);

		// 3. Сериализуем Root Signature
		Microsoft::WRL::ComPtr<ID3DBlob> signature;
		Microsoft::WRL::ComPtr<ID3DBlob> error;

		HRESULT hr = D3D12SerializeVersionedRootSignature(
			&rootSignatureDescriptor,
			&signature,
			&error
		);

		if (FAILED(hr))
		{
			if (error)
				OutputDebugStringA(
					(char*)error->GetBufferPointer()
				);

			throw std::runtime_error("Root Signature serialization failed");
		}

		// 4. Создаём настоящий Root Signature
		hr = my_device->CreateRootSignature(
			0,
			signature->GetBufferPointer(),
			signature->GetBufferSize(),
			IID_PPV_ARGS(&m_rootSignature)
		);

		if (FAILED(hr))
		{
			throw std::runtime_error("Root Signature creation failed");
		}
	}
	//Create the Pipeline state :compiling and loading shaders
	{
		Microsoft::WRL::ComPtr<ID3DBlob> vertexShader;
		Microsoft::WRL::ComPtr<ID3DBlob> pixelShader;
#if  defined(_DEBUG)
		UINT compilerFlags = D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#else
		UINT compilerFlags = 0;
#endif
		Microsoft::WRL::ComPtr<ID3DBlob> errors;

		HRESULT hr = D3DCompileFromFile(GetAssettsFullPath(L"shaders3d.hlsl").c_str(),
			nullptr, nullptr, "VSMain", "vs_5_0", compilerFlags, 0, &vertexShader, &errors);
		if (FAILED(hr))
		{
			if (errors) OutputDebugStringA((char*)errors->GetBufferPointer());

			std::wstring path = GetAssettsFullPath(L"shaders3d.hlsl");
			wchar_t msg[1024];
			swprintf_s(msg, L"VS compile failed\nHRESULT: 0x%08X\nPath: %s", (unsigned)hr, path.c_str());
			MessageBoxW(nullptr, msg, L"Shader error", MB_OK | MB_ICONERROR);
			throw std::runtime_error("VS compile failed");
		}

		errors.Reset();
		hr = D3DCompileFromFile(GetAssettsFullPath(L"shaders3d.hlsl").c_str(),
			nullptr, nullptr, "PSMain", "ps_5_0", compilerFlags, 0, &pixelShader, &errors);
		if (FAILED(hr))
		{
			if (errors) OutputDebugStringA((char*)errors->GetBufferPointer());
			throw std::runtime_error("PS compile failed");
		}

		Microsoft::WRL::ComPtr<ID3DBlob> skyVS, skyPS;
		errors.Reset();
		hr = D3DCompileFromFile(GetAssettsFullPath(L"shaders3d.hlsl").c_str(),
			nullptr, nullptr, "VSSky", "vs_5_0", compilerFlags, 0, &skyVS, &errors);
		if (FAILED(hr)) { if (errors) OutputDebugStringA((char*)errors->GetBufferPointer()); throw std::runtime_error("Sky VS compile failed"); }

		errors.Reset();
		hr = D3DCompileFromFile(GetAssettsFullPath(L"shaders3d.hlsl").c_str(),
			nullptr, nullptr, "PSSky", "ps_5_0", compilerFlags, 0, &skyPS, &errors);
		if (FAILED(hr)) { if (errors) OutputDebugStringA((char*)errors->GetBufferPointer()); throw std::runtime_error("Sky PS compile failed"); }

		Microsoft::WRL::ComPtr<ID3DBlob> shadowVS;
		errors.Reset();
		hr = D3DCompileFromFile(GetAssettsFullPath(L"shaders3d.hlsl").c_str(),
			nullptr, nullptr, "VSShadow", "vs_5_0", compilerFlags, 0, &shadowVS, &errors);
		if (FAILED(hr)) { if (errors) OutputDebugStringA((char*)errors->GetBufferPointer()); throw std::runtime_error("Shadow VS compile failed"); }

		//Vertex Input Layout
		D3D12_INPUT_ELEMENT_DESC inputElementDescription[] =
		{
		  {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,   0, 0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
	      {"COLOR",   0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,12,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
	      {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,      0,28,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
	      {"NORMAL",  0,DXGI_FORMAT_R32G32B32_FLOAT,   0,36,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
		  {"TANGENT",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,48,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
		};

		//PSD
		D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDescriptor = {};
		psoDescriptor.InputLayout = { inputElementDescription, _countof(inputElementDescription) };
		psoDescriptor.pRootSignature = m_rootSignature.Get();
		psoDescriptor.VS = CD3DX12_SHADER_BYTECODE(vertexShader.Get());
		psoDescriptor.PS = CD3DX12_SHADER_BYTECODE(pixelShader.Get());
		psoDescriptor.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
		psoDescriptor.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
		psoDescriptor.DepthStencilState.StencilEnable = FALSE;
		psoDescriptor.SampleMask = UINT_MAX;
		psoDescriptor.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		psoDescriptor.NumRenderTargets = 1;
		psoDescriptor.RTVFormats[0] = HdrFormat;
		psoDescriptor.SampleDesc.Count = MsaaSamples;
		psoDescriptor.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);   // отсечение задних граней
		psoDescriptor.DepthStencilState.DepthEnable = TRUE;
		psoDescriptor.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
		psoDescriptor.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
		psoDescriptor.DSVFormat = DXGI_FORMAT_D32_FLOAT;
		my_device->CreateGraphicsPipelineState(&psoDescriptor, IID_PPV_ARGS(&m_pipelineState));

		D3D12_GRAPHICS_PIPELINE_STATE_DESC skyDesc = psoDescriptor;
		skyDesc.InputLayout = { nullptr, 0 };
		skyDesc.VS = CD3DX12_SHADER_BYTECODE(skyVS.Get());
		skyDesc.PS = CD3DX12_SHADER_BYTECODE(skyPS.Get());
		skyDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
		skyDesc.DepthStencilState.DepthEnable = FALSE;
		skyDesc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
		my_device->CreateGraphicsPipelineState(&skyDesc, IID_PPV_ARGS(&m_pipelineStateSky));

		{
			D3D12_STATIC_SAMPLER_DESC cs = {};
			cs.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
			cs.AddressU = cs.AddressV = cs.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
			cs.MaxLOD = D3D12_FLOAT32_MAX;
			cs.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
			cs.ShaderRegister = 0;
			cs.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

			auto makeRoot = [&](UINT srvCount, Microsoft::WRL::ComPtr<ID3D12RootSignature>& out)
				{
					CD3DX12_DESCRIPTOR_RANGE1 rg;
					rg.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, srvCount, 0, 0, D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE);
					CD3DX12_ROOT_PARAMETER1 p[2];
					p[0].InitAsConstants(8, 2, 0, D3D12_SHADER_VISIBILITY_PIXEL);          // b2
					p[1].InitAsDescriptorTable(1, &rg, D3D12_SHADER_VISIBILITY_PIXEL);
					CD3DX12_VERSIONED_ROOT_SIGNATURE_DESC d;
					d.Init_1_1(2, p, 1, &cs, D3D12_ROOT_SIGNATURE_FLAG_NONE);
					Microsoft::WRL::ComPtr<ID3DBlob> sig, err;
					if (FAILED(D3D12SerializeVersionedRootSignature(&d, &sig, &err)))
					{
						if (err) OutputDebugStringA((char*)err->GetBufferPointer());
						throw std::runtime_error("post root serialize failed");
					}
					my_device->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&out));
				};
			makeRoot(1, m_postRoot);       // t0
			makeRoot(1 + BloomLevels, m_tonemapRoot);   // t0..t4

			auto compile = [&](const char* entry, const char* target, Microsoft::WRL::ComPtr<ID3DBlob>& blob)
				{
					errors.Reset();
					HRESULT h2 = D3DCompileFromFile(GetAssettsFullPath(L"post.hlsl").c_str(),
						nullptr, nullptr, entry, target, compilerFlags, 0, &blob, &errors);
					if (FAILED(h2))
					{
						if (errors) OutputDebugStringA((char*)errors->GetBufferPointer());
						throw std::runtime_error(std::string("post compile failed: ") + entry);
					}
				};
			Microsoft::WRL::ComPtr<ID3DBlob> pvs, pBright, pBlur, pCopy, pTone;
			compile("VSFull", "vs_5_0", pvs);
			compile("PSBright", "ps_5_0", pBright);
			compile("PSBlur", "ps_5_0", pBlur);
			compile("PSCopy", "ps_5_0", pCopy);
			compile("PSTonemap", "ps_5_0", pTone);

			D3D12_GRAPHICS_PIPELINE_STATE_DESC pd = skyDesc;      // без глубины, culling off, без input layout
			pd.VS = CD3DX12_SHADER_BYTECODE(pvs.Get());
			pd.SampleDesc.Count = 1;
			pd.DSVFormat = DXGI_FORMAT_UNKNOWN;

			pd.pRootSignature = m_postRoot.Get();
			pd.RTVFormats[0] = HdrFormat;
			pd.PS = CD3DX12_SHADER_BYTECODE(pBright.Get());
			my_device->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&m_psoBright));
			pd.PS = CD3DX12_SHADER_BYTECODE(pBlur.Get());
			my_device->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&m_psoBlur));
			pd.PS = CD3DX12_SHADER_BYTECODE(pCopy.Get());
			my_device->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&m_psoCopy));

			pd.pRootSignature = m_tonemapRoot.Get();
			pd.RTVFormats[0] = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
			pd.PS = CD3DX12_SHADER_BYTECODE(pTone.Get());
			my_device->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&m_pipelineStateTonemap));
		}

		D3D12_GRAPHICS_PIPELINE_STATE_DESC shDesc = psoDescriptor;
		shDesc.VS = CD3DX12_SHADER_BYTECODE(shadowVS.Get());
		shDesc.PS = { nullptr, 0 };
		shDesc.NumRenderTargets = 0;
		shDesc.RTVFormats[0] = DXGI_FORMAT_UNKNOWN;
		shDesc.RasterizerState.SlopeScaledDepthBias = 2.0f;   // защита от «ряби» на наклонных гранях
		shDesc.SampleDesc.Count = 1;
		my_device->CreateGraphicsPipelineState(&shDesc, IID_PPV_ARGS(&m_pipelineStateShadow));

		{   // ---- prepass для SSAO ----
			Microsoft::WRL::ComPtr<ID3DBlob> ppPS;
			errors.Reset();
			hr = D3DCompileFromFile(GetAssettsFullPath(L"shaders3d.hlsl").c_str(),
				nullptr, nullptr, "PSPrepass", "ps_5_0", compilerFlags, 0, &ppPS, &errors);
			if (FAILED(hr)) { if (errors) OutputDebugStringA((char*)errors->GetBufferPointer()); throw std::runtime_error("Prepass PS compile failed"); }

			D3D12_GRAPHICS_PIPELINE_STATE_DESC pp = psoDescriptor;   // ещё без правок для glow
			pp.PS = CD3DX12_SHADER_BYTECODE(ppPS.Get());
			pp.SampleDesc.Count = 1;
			pp.RTVFormats[0] = HdrFormat;
			my_device->CreateGraphicsPipelineState(&pp, IID_PPV_ARGS(&m_pipelineStatePrepass));
		}

		{   // ---- SSAO: root signature и два PSO ----
			CD3DX12_DESCRIPTOR_RANGE1 rg;
			rg.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE);
			CD3DX12_ROOT_PARAMETER1 p[2];
			p[0].InitAsConstantBufferView(0, 0, D3D12_ROOT_DESCRIPTOR_FLAG_NONE, D3D12_SHADER_VISIBILITY_PIXEL);
			p[1].InitAsDescriptorTable(1, &rg, D3D12_SHADER_VISIBILITY_PIXEL);

			D3D12_STATIC_SAMPLER_DESC ps = {};
			ps.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
			ps.AddressU = ps.AddressV = ps.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
			ps.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
			ps.MaxLOD = D3D12_FLOAT32_MAX;
			ps.ShaderRegister = 0;
			ps.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

			CD3DX12_VERSIONED_ROOT_SIGNATURE_DESC d;
			d.Init_1_1(2, p, 1, &ps, D3D12_ROOT_SIGNATURE_FLAG_NONE);
			Microsoft::WRL::ComPtr<ID3DBlob> sig, err;
			if (FAILED(D3D12SerializeVersionedRootSignature(&d, &sig, &err)))
			{
				if (err) OutputDebugStringA((char*)err->GetBufferPointer());
				throw std::runtime_error("SSAO root serialize failed");
			}
			my_device->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&m_ssaoRoot));

			auto comp = [&](const char* entry, const char* target, Microsoft::WRL::ComPtr<ID3DBlob>& b)
				{
					errors.Reset();
					HRESULT h2 = D3DCompileFromFile(GetAssettsFullPath(L"ssao.hlsl").c_str(),
						nullptr, nullptr, entry, target, compilerFlags, 0, &b, &errors);
					if (FAILED(h2))
					{
						if (errors) OutputDebugStringA((char*)errors->GetBufferPointer());
						throw std::runtime_error(std::string("ssao compile failed: ") + entry);
					}
				};
			Microsoft::WRL::ComPtr<ID3DBlob> svs, sps, sbp;
			comp("VSFull", "vs_5_0", svs);
			comp("PSSsao", "ps_5_0", sps);
			comp("PSSsaoBlur", "ps_5_0", sbp);

			D3D12_GRAPHICS_PIPELINE_STATE_DESC sd = skyDesc;   // без глубины, без input layout, culling off
			sd.pRootSignature = m_ssaoRoot.Get();
			sd.VS = CD3DX12_SHADER_BYTECODE(svs.Get());
			sd.SampleDesc.Count = 1;
			sd.DSVFormat = DXGI_FORMAT_UNKNOWN;
			sd.RTVFormats[0] = DXGI_FORMAT_R8_UNORM;
			sd.PS = CD3DX12_SHADER_BYTECODE(sps.Get());
			my_device->CreateGraphicsPipelineState(&sd, IID_PPV_ARGS(&m_psoSsao));
			sd.PS = CD3DX12_SHADER_BYTECODE(sbp.Get());
			my_device->CreateGraphicsPipelineState(&sd, IID_PPV_ARGS(&m_psoSsaoBlur));
		}

		D3D12_RENDER_TARGET_BLEND_DESC glowBlend = {};
		glowBlend.BlendEnable = TRUE;
		glowBlend.LogicOpEnable = FALSE;
		glowBlend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
		glowBlend.DestBlend = D3D12_BLEND_ONE;
		glowBlend.BlendOp = D3D12_BLEND_OP_ADD;
		glowBlend.SrcBlendAlpha = D3D12_BLEND_ONE;
		glowBlend.DestBlendAlpha = D3D12_BLEND_ZERO;
		glowBlend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
		glowBlend.LogicOp = D3D12_LOGIC_OP_NOOP;
		glowBlend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

		psoDescriptor.BlendState.RenderTarget[0] = glowBlend;
		psoDescriptor.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
		psoDescriptor.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
		my_device->CreateGraphicsPipelineState(&psoDescriptor, IID_PPV_ARGS(&m_pipelineStateGlow));
	}

	//Create Command Last
	my_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_commandAllocator.Get(), m_pipelineState.Get(), IID_PPV_ARGS(&m_commandList));

	//Vertex Buffer
	{
		std::vector<Vertex> verts;
		std::vector<UINT32> idx;

		// углы грани перечисляются ПО ЧАСОВОЙ при взгляде на неё снаружи
		auto addFace = [&](DirectX::XMFLOAT3 tl, DirectX::XMFLOAT3 tr,
			DirectX::XMFLOAT3 br, DirectX::XMFLOAT3 bl,
			DirectX::XMFLOAT4 c, DirectX::XMFLOAT3 n)
			{
				using namespace DirectX;
				XMVECTOR T = XMVector3Normalize(XMLoadFloat3(&tr) - XMLoadFloat3(&tl));   // U растёт tl -> tr
				XMVECTOR Bv = XMLoadFloat3(&bl) - XMLoadFloat3(&tl);                       // V растёт tl -> bl
				float w = XMVectorGetX(XMVector3Dot(XMVector3Cross(XMLoadFloat3(&n), T), Bv)) < 0 ? -1.0f : 1.0f;
				XMFLOAT4 t; XMStoreFloat3((XMFLOAT3*)&t, T); t.w = w;

				UINT32 b = (UINT32)verts.size();
				verts.push_back({ tl, c, {0.0f, 0.0f}, n, t });
				verts.push_back({ tr, c, {1.0f, 0.0f}, n, t });
				verts.push_back({ br, c, {1.0f, 1.0f}, n, t });
				verts.push_back({ bl, c, {0.0f, 1.0f}, n, t });
				UINT32 f[] = { 0, 1, 2,  0, 2, 3 };
				for (UINT32 i : f) idx.push_back(b + i);
			};

		const float h = 0.5f;
		addFace({ -h, h,-h }, { h, h,-h }, { h,-h,-h }, { -h,-h,-h }, { 1.0f, 0.2f, 0.2f, 1.0f }, { 0, 0,-1 });   // -Z
		addFace({ h, h, h }, { -h, h, h }, { -h,-h, h }, { h,-h, h }, { 0.2f, 1.0f, 0.2f, 1.0f }, { 0, 0, 1 });   // +Z
		addFace({ h, h,-h }, { h, h, h }, { h,-h, h }, { h,-h,-h }, { 0.2f, 0.4f, 1.0f, 1.0f }, { 1, 0, 0 });   // +X
		addFace({ -h, h, h }, { -h, h,-h }, { -h,-h,-h }, { -h,-h, h }, { 1.0f, 1.0f, 0.2f, 1.0f }, { -1, 0, 0 });   // -X
		addFace({ -h, h, h }, { h, h, h }, { h, h,-h }, { -h, h,-h }, { 0.2f, 1.0f, 1.0f, 1.0f }, { 0, 1, 0 });   // +Y
		addFace({ h,-h, h }, { -h,-h, h }, { -h,-h,-h }, { h,-h,-h }, { 1.0f, 0.2f, 1.0f, 1.0f }, { 0,-1, 0 });   // -Y

		m_cube = { (UINT)idx.size(), 0, 0 };
		const UINT floorIndexBase = (UINT)idx.size();
		const float fh = 8.0f;     // половина стороны, пол 16 x 16
		const float fy = -1.0f;    // высота пола
		addFace({ -fh, fy, fh }, { fh, fy, fh }, { fh, fy,-fh }, { -fh, fy,-fh },
			{ 0.6f, 0.65f, 0.7f, 1.0f }, { 0, 1, 0 });
		m_floor = { 6, floorIndexBase, 0 };
		// ---- шар ----
		const UINT sphereVertexBase = (UINT)verts.size();
		const UINT sphereIndexBase = (UINT)idx.size();

		const int stacks = 16;
		const int slices = 32;
		const float radius = 0.6f;
		const float pi = 3.14159265f;

		for (int i = 0; i <= stacks; ++i)
		{
			float phi = pi * i / stacks;
			float y = radius * cosf(phi);
			float ring = radius * sinf(phi);

			for (int j = 0; j <= slices; ++j)
			{
				float theta = 2.0f * pi * j / slices;
				float v = (float)i / stacks;
				DirectX::XMFLOAT4 col = { 1.0f - 0.7f * v, 0.5f, 0.3f + 0.7f * v, 1.0f };
				float nx = sinf(phi) * cosf(theta);
				float ny = cosf(phi);
				float nz = sinf(phi) * sinf(theta);

				verts.push_back({ {radius * nx, radius * ny, radius * nz}, col,
				  {(float)j / slices, v}, {nx, ny, nz},
				  { -sinf(theta), 0.0f, cosf(theta), 1.0f } });
			}
		}
	    
		for (int i = 0; i < stacks; ++i)
			for (int j = 0; j < slices; ++j)
			{
				UINT32 a = (UINT32)(i * (slices + 1) + j);
				UINT32 b = a + slices + 1;
				UINT32 f[] = { a, a + 1, b + 1,  a, b + 1, b };
				for (UINT32 k : f) idx.push_back(k);
			}
		m_sphere = { (UINT)idx.size() - sphereIndexBase, sphereIndexBase, (INT)sphereVertexBase };

		m_model = LoadObj(GetAssettsFullPath(L"model.mdl"), verts, idx);

		// помощник: создать upload-буфер и залить в него данные
		auto createBuffer = [&](const void* data, UINT size, Microsoft::WRL::ComPtr<ID3D12Resource>& res)
			{
				CD3DX12_HEAP_PROPERTIES hp(D3D12_HEAP_TYPE_UPLOAD);
				CD3DX12_RESOURCE_DESC rd = CD3DX12_RESOURCE_DESC::Buffer(size);
				my_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
					D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&res));
				UINT8* p;
				CD3DX12_RANGE rr(0, 0);
				res->Map(0, &rr, reinterpret_cast<void**>(&p));
				memcpy(p, data, size);
				res->Unmap(0, nullptr);
			};

		const UINT vbSize = (UINT)(verts.size() * sizeof(Vertex));
		const UINT ibSize = (UINT)(idx.size() * sizeof(UINT32));
		createBuffer(verts.data(), vbSize, m_vertexBuffer);
		createBuffer(idx.data(), ibSize, m_indexBuffer);

		m_vertexBufferViews.BufferLocation = m_vertexBuffer->GetGPUVirtualAddress();
		m_vertexBufferViews.StrideInBytes = sizeof(Vertex);
		m_vertexBufferViews.SizeInBytes = vbSize;

		m_indexBufferView.BufferLocation = m_indexBuffer->GetGPUVirtualAddress();
		m_indexBufferView.Format = DXGI_FORMAT_R32_UINT;
		m_indexBufferView.SizeInBytes = ibSize;
	}
	{
		const UINT size = MaxFxQuads * 6 * sizeof(Vertex);
		CD3DX12_HEAP_PROPERTIES hp(D3D12_HEAP_TYPE_UPLOAD);
		CD3DX12_RESOURCE_DESC rd = CD3DX12_RESOURCE_DESC::Buffer(size);
		my_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
			D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&m_fxBuffer));

		CD3DX12_RANGE rr(0, 0);
		m_fxBuffer->Map(0, &rr, reinterpret_cast<void**>(&m_fxMapped));   // держим замапленным

		m_fxView.BufferLocation = m_fxBuffer->GetGPUVirtualAddress();
		m_fxView.StrideInBytes = sizeof(Vertex);
		m_fxView.SizeInBytes = size;
	}
	std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> uploadKeep;
	Microsoft::WRL::ComPtr<ID3D12Resource> textureUploadHeap;
	{
		//D3D12_DESCRIPTOR_HEAP_DESC srvHeapDesc = {};
		//srvHeapDesc.NumDescriptors = 2 * MaxTextures;
		//srvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
		//srvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
		//my_device->CreateDescriptorHeap(&srvHeapDesc, IID_PPV_ARGS(&m_srvHeap));
		//m_srvInc = my_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
		//D3D12_RESOURCE_DESC textureDesc = {};
		//textureDesc.MipLevels = 1;
		//textureDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		//textureDesc.Width = TextureWidth;
		//textureDesc.Height = TextureHeight;
		//textureDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
		//textureDesc.DepthOrArraySize = 1;
		//textureDesc.SampleDesc.Count = 1;
		//textureDesc.SampleDesc.Quality = 0;
		//textureDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;

		//CD3DX12_HEAP_PROPERTIES defaultHeapProps(D3D12_HEAP_TYPE_DEFAULT);
		//my_device->CreateCommittedResource(&defaultHeapProps, D3D12_HEAP_FLAG_NONE, &textureDesc,
		//	D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&m_texture));

		//const UINT64 uploadSize = GetRequiredIntermediateSize(m_texture.Get(), 0, 1);
		//CD3DX12_HEAP_PROPERTIES uploadHeapProps(D3D12_HEAP_TYPE_UPLOAD);
		//CD3DX12_RESOURCE_DESC uploadDesc = CD3DX12_RESOURCE_DESC::Buffer(uploadSize);
		//my_device->CreateCommittedResource(&uploadHeapProps, D3D12_HEAP_FLAG_NONE, &uploadDesc,
		//	D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&textureUploadHeap));

		//std::vector<UINT8> texels = GetTextureData();

		//D3D12_SUBRESOURCE_DATA textureData = {};
		//textureData.pData = texels.data();
		//textureData.RowPitch = TextureWidth * TexturePixelSize;
		//textureData.SlicePitch = textureData.RowPitch * TextureHeight;

		//UpdateSubresources(m_commandList.Get(), m_texture.Get(), textureUploadHeap.Get(), 0, 0, 1, &textureData);

		//CD3DX12_RESOURCE_BARRIER texBarrier = CD3DX12_RESOURCE_BARRIER::Transition(m_texture.Get(),
		//	D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		//m_commandList->ResourceBarrier(1, &texBarrier);

		//D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
		//srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		//srvDesc.Format = textureDesc.Format;
		//srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		//srvDesc.Texture2D.MipLevels = 1;
		//my_device->CreateShaderResourceView(m_texture.Get(), &srvDesc, m_srvHeap->GetCPUDescriptorHandleForHeapStart());
		D3D12_DESCRIPTOR_HEAP_DESC srvHeapDesc = {};
		srvHeapDesc.NumDescriptors = 4 * MaxTextures + 1;
		srvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
		srvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
		my_device->CreateDescriptorHeap(&srvHeapDesc, IID_PPV_ARGS(&m_srvHeap));
		m_srvInc = my_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

		std::vector<UINT8> texels = GetTextureData();
		CreateTextureWithMips(texels.data(), TextureWidth, TextureHeight, m_texture, textureUploadHeap);

		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srvDesc.Texture2D.MipLevels = (UINT)-1;
		my_device->CreateShaderResourceView(m_texture.Get(), &srvDesc, m_srvHeap->GetCPUDescriptorHandleForHeapStart());
	}
	{
		CD3DX12_HEAP_PROPERTIES hp(D3D12_HEAP_TYPE_DEFAULT);

		D3D12_RESOURCE_DESC hdrDesc =
			CD3DX12_RESOURCE_DESC::Tex2D(
				DXGI_FORMAT_R16G16B16A16_FLOAT,
				m_weight,
				m_height,
				1,
				1,
				1,
				0,
				D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET
			);

		D3D12_CLEAR_VALUE hdrClear = {};
		hdrClear.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
		hdrClear.Color[0] = 0.0f;
		hdrClear.Color[1] = 0.0f;
		hdrClear.Color[2] = 0.0f;
		hdrClear.Color[3] = 1.0f;

	   my_device->CreateCommittedResource(
			&hp,
			D3D12_HEAP_FLAG_NONE,
			&hdrDesc,
			D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
			&hdrClear,
			IID_PPV_ARGS(&m_hdrResolved)
		);
	}
	{
		D3D12_DESCRIPTOR_HEAP_DESC hdrHeapDesc = {};
		hdrHeapDesc.NumDescriptors = 1;
		hdrHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
		hdrHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;

		my_device->CreateDescriptorHeap(
			&hdrHeapDesc,
			IID_PPV_ARGS(&m_hdrSrvHeap)
		);

		// SRV для m_hdrResolved
		D3D12_SHADER_RESOURCE_VIEW_DESC hdrSrvDesc = {};
		hdrSrvDesc.Shader4ComponentMapping =
			D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;

		hdrSrvDesc.Format = HdrFormat;
		hdrSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		hdrSrvDesc.Texture2D.MipLevels = 1;

		my_device->CreateShaderResourceView(
			m_hdrResolved.Get(),
			&hdrSrvDesc,
			m_hdrSrvHeap->GetCPUDescriptorHandleForHeapStart()
		);
	}
	{
		CD3DX12_RESOURCE_DESC sd = CD3DX12_RESOURCE_DESC::Tex2D(
			DXGI_FORMAT_R32_TYPELESS, ShadowMapSize, ShadowMapSize, 1, 1, 1, 0,
			D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
		D3D12_CLEAR_VALUE cv = {};
		cv.Format = DXGI_FORMAT_D32_FLOAT;
		cv.DepthStencil.Depth = 1.0f;
		CD3DX12_HEAP_PROPERTIES hp(D3D12_HEAP_TYPE_DEFAULT);
		my_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &sd,
			D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &cv, IID_PPV_ARGS(&m_shadowMap));

		D3D12_DESCRIPTOR_HEAP_DESC dh = {};
		dh.NumDescriptors = 1;
		dh.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
		my_device->CreateDescriptorHeap(&dh, IID_PPV_ARGS(&m_shadowDsvHeap));

		D3D12_DEPTH_STENCIL_VIEW_DESC dsv = {};
		dsv.Format = DXGI_FORMAT_D32_FLOAT;
		dsv.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
		my_device->CreateDepthStencilView(m_shadowMap.Get(), &dsv, m_shadowDsvHeap->GetCPUDescriptorHandleForHeapStart());

		D3D12_SHADER_RESOURCE_VIEW_DESC sv = {};
		sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		sv.Format = DXGI_FORMAT_R32_FLOAT;
		sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		sv.Texture2D.MipLevels = 1;
		CD3DX12_CPU_DESCRIPTOR_HANDLE srvSlot1(m_srvHeap->GetCPUDescriptorHandleForHeapStart(), 1, m_srvInc);
		my_device->CreateShaderResourceView(m_shadowMap.Get(), &sv, srvSlot1);

		m_shadowViewport = { 0.0f, 0.0f, (float)ShadowMapSize, (float)ShadowMapSize, 0.0f, 1.0f };
		m_shadowScissor = { 0, 0, (LONG)ShadowMapSize, (LONG)ShadowMapSize };
	}
	{
       const UINT size = (sizeof(LightData) + 255) & ~255u;
	   CD3DX12_HEAP_PROPERTIES hp(D3D12_HEAP_TYPE_UPLOAD);
	   CD3DX12_RESOURCE_DESC rd = CD3DX12_RESOURCE_DESC::Buffer(size);
	   my_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
	   D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&m_lightBuffer));
	   CD3DX12_RANGE rr(0, 0);
	   m_lightBuffer->Map(0, &rr, reinterpret_cast<void**>(&m_lightMapped));
    }
	CreateSsaoResources();
	{
		auto nd = GetNormalData();
		SetNormalSlot(0, nd.data(), TextureWidth, TextureHeight, uploadKeep);
	}
	{
		auto md = GetMRData();
		SetMRSlot(0, md.data(), TextureWidth, TextureHeight, uploadKeep);
	}
	m_textureCount = 1;
	UINT modelTex = LoadTextureFile(L"D:\\Мои проект\\3d Game Engine last\\model.png", uploadKeep);

	m_objects.clear();
	{   // пол
		auto& f = AddObject(2, { 0.0f, 0.0f, 0.0f }, 1.0f);
		f.mat.metallic = 1.0f;
		f.mat.roughness = 1.0f;
	}
	{   // куб с оранжевым ореолом
		auto& o = AddObject(0, { -1.2f, 0.0f, 0.0f }, 1.0f);
		o.rotSpeed = { 0.625f, 1.25f, 0.0f };
		o.mat.glow = true; o.mat.glowColor = { 1.0f, 0.63f, 0.16f }; o.mat.glowSize = 1.0f;
	}
	{   // шар с синим ореолом
		auto& o = AddObject(1, { 1.2f, 0.0f, 0.0f }, 1.0f);
		o.rotSpeed = { 0.0f, -1.25f, 0.0f };
		o.mat.pulse = 0.1f;
		o.mat.glow = true; o.mat.glowColor = { 0.3f, 0.6f, 1.0f }; o.mat.glowSize = 1.1f;
	}

	AddObject(0, { -3.0f, -0.7f,  2.0f }, 0.6f).rotSpeed = { 0.0f,  0.625f, 0.0f };
	AddObject(0, { 3.5f, -0.5f, -2.0f }, 1.0f).rotSpeed = { 0.0f, -0.375f, 0.0f };

	auto ball = [&](DirectX::XMFLOAT3 p, float s, float rest, DirectX::XMFLOAT3 v)
		{
			auto& o = AddObject(1, p, s);
			o.dynamic = true; o.restitution = rest; o.vel = v;
		};
	ball({ -3.0f, -0.4f,  3.0f }, 1.0f, 0.7f, { 3.0f, 0.0f, 0.0f });
	ball({ 3.0f, -0.4f,  3.0f }, 0.6f, 0.7f, { -3.0f, 0.0f, 0.0f });
	ball({ 0.0f,  3.0f, -3.0f }, 0.8f, 0.5f, { 0.0f, 0.0f, 0.0f });
	ball({ 0.1f, -0.4f, -3.0f }, 1.0f, 0.3f, { 0.0f, 0.0f, 0.0f });
	ball({ 0.1f, -0.4f, -3.0f }, 1.0f, 0.3f, { 0.0f, 0.0f, 0.0f });

	// модель из OBJ (меш номер 3)
	auto& obj = AddObject(3, { 0.0f, -0.25f, -2.0f }, 2.0f);
	obj.mat.textureId = modelTex;

	for (int i = 0; i < 5; ++i)
	{
		const float r = i / 4.0f;
		auto& a = AddObject(1, { -2.0f + i * 1.0f, -0.4f, 5.0f }, 0.7f);
		a.mat.metallic = 0.0f;  a.mat.roughness = 0.1f + 0.9f * r;   // пластик
		auto& b = AddObject(1, { -2.0f + i * 1.0f,  0.6f, 5.0f }, 0.7f);
		b.mat.metallic = 1.0f;  b.mat.roughness = 0.1f + 0.9f * r;   // металл
	}
	//Synchronization objects,upload to GPU
	{
		my_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence));
		m_fenceValue = 1;

		m_fenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
		if (m_fenceEvent == nullptr)
		{
			throw std::runtime_error("CreateEvent failed");
		}
		HRESULT hr = m_commandList->Close();

		if (FAILED(hr))
			throw std::runtime_error("CommandList Close failed");

		// Отправляем команды на GPU
		ID3D12CommandList* ppCommandLists[] =
		{
			m_commandList.Get()
		};

		m_commandQueue->ExecuteCommandLists(
			_countof(ppCommandLists),
			ppCommandLists
		);

		WaitforPreviousFrame();
	}
}

void Game3::PopulateCommandList()
{
	m_constants.time = m_time;
	m_constants.mode = 0.0f;

	m_commandAllocator->Reset();
	m_commandList->Reset(m_commandAllocator.Get(), m_pipelineState.Get());
	m_commandList->SetGraphicsRootSignature(m_rootSignature.Get());
	m_commandList->SetGraphicsRootConstantBufferView(2, m_lightBuffer->GetGPUVirtualAddress());
	m_commandList->RSSetViewports(1, &m_viewport);
	m_commandList->RSSetScissorRects(1, &m_scissorRect);

	
	CD3DX12_RESOURCE_BARRIER toDepth = CD3DX12_RESOURCE_BARRIER::Transition(m_shadowMap.Get(),
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_DEPTH_WRITE);
	m_commandList->ResourceBarrier(1, &toDepth);

	D3D12_CPU_DESCRIPTOR_HANDLE shDsv = m_shadowDsvHeap->GetCPUDescriptorHandleForHeapStart();
	m_commandList->OMSetRenderTargets(0, nullptr, FALSE, &shDsv);
	m_commandList->ClearDepthStencilView(shDsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
	m_commandList->RSSetViewports(1, &m_shadowViewport);
	m_commandList->RSSetScissorRects(1, &m_shadowScissor);

	m_commandList->SetPipelineState(m_pipelineStateShadow.Get());
	m_commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_commandList->IASetVertexBuffers(0, 1, &m_vertexBufferViews);
	m_commandList->IASetIndexBuffer(&m_indexBufferView);

	for (const SceneObject& o : m_objects)
	{
		if (o.meshId == 2) continue;                 // пол тени не отбрасывает
		m_constants.mvp = o.lightMvp;
		m_constants.pulse = o.mat.pulse;
		m_commandList->SetGraphicsRoot32BitConstants(0, 44, &m_constants, 0);
		const auto& m = MeshOf(o.meshId);
		m_commandList->DrawIndexedInstanced(m.indexCount, 1, m.firstIndex, m.baseVertex, 0);
	}

	CD3DX12_RESOURCE_BARRIER toSrv = CD3DX12_RESOURCE_BARRIER::Transition(m_shadowMap.Get(),
		D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	m_commandList->ResourceBarrier(1, &toSrv);

	m_commandList->RSSetViewports(1, &m_viewport);   // вернуть основной viewport
	m_commandList->RSSetScissorRects(1, &m_scissorRect);
	// ===== prepass: нормаль + глубина (без MSAA) =====
	{
		CD3DX12_RESOURCE_BARRIER b = CD3DX12_RESOURCE_BARRIER::Transition(m_gbuffer.Get(),
			D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
		m_commandList->ResourceBarrier(1, &b);

		D3D12_CPU_DESCRIPTOR_HANDLE grtv = m_ssaoRtvHeap->GetCPUDescriptorHandleForHeapStart();
		D3D12_CPU_DESCRIPTOR_HANDLE gdsv = m_ssaoDsvHeap->GetCPUDescriptorHandleForHeapStart();
		m_commandList->OMSetRenderTargets(1, &grtv, FALSE, &gdsv);
		const float gclr[4] = { 0, 0, 1, 1000 };
		m_commandList->ClearRenderTargetView(grtv, gclr, 0, nullptr);
		m_commandList->ClearDepthStencilView(gdsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

		m_commandList->SetPipelineState(m_pipelineStatePrepass.Get());
		m_commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		m_commandList->IASetVertexBuffers(0, 1, &m_vertexBufferViews);
		m_commandList->IASetIndexBuffer(&m_indexBufferView);

		m_constants.mode = 0.0f;
		for (const SceneObject& o : m_objects)
		{
			m_constants.mvp = o.mvp;
			m_constants.world = o.world;
			m_constants.pulse = o.mat.pulse;
			m_commandList->SetGraphicsRoot32BitConstants(0, 48, &m_constants, 0);
			const auto& m = MeshOf(o.meshId);
			m_commandList->DrawIndexedInstanced(m.indexCount, 1, m.firstIndex, m.baseVertex, 0);
		}

		b = CD3DX12_RESOURCE_BARRIER::Transition(m_gbuffer.Get(),
			D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		m_commandList->ResourceBarrier(1, &b);
	}

	// ===== SSAO + размытие =====
	{
		m_commandList->SetGraphicsRootSignature(m_ssaoRoot.Get());
		ID3D12DescriptorHeap* sh[] = { m_ssaoSrvHeap.Get() };
		m_commandList->SetDescriptorHeaps(1, sh);
		m_commandList->SetGraphicsRootConstantBufferView(0, m_ssaoCB->GetGPUVirtualAddress());
		m_commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

		auto fullPass = [&](ID3D12Resource* dst, UINT rtvSlot, UINT srvSlot, ID3D12PipelineState* pso)
			{
				CD3DX12_RESOURCE_BARRIER b1 = CD3DX12_RESOURCE_BARRIER::Transition(dst,
					D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
				m_commandList->ResourceBarrier(1, &b1);

				CD3DX12_CPU_DESCRIPTOR_HANDLE rtv(m_ssaoRtvHeap->GetCPUDescriptorHandleForHeapStart(),
					rtvSlot, m_rtvDescriptorHeapSize);
				m_commandList->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
				m_commandList->SetPipelineState(pso);
				CD3DX12_GPU_DESCRIPTOR_HANDLE src(m_ssaoSrvHeap->GetGPUDescriptorHandleForHeapStart(), srvSlot, m_srvInc);
				m_commandList->SetGraphicsRootDescriptorTable(1, src);
				m_commandList->DrawInstanced(3, 1, 0, 0);

				CD3DX12_RESOURCE_BARRIER b2 = CD3DX12_RESOURCE_BARRIER::Transition(dst,
					D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
				m_commandList->ResourceBarrier(1, &b2);
			};
		fullPass(m_ssaoRaw.Get(), 1, 0, m_psoSsao.Get());       // gbuffer -> raw
		fullPass(m_ssaoBlur.Get(), 2, 1, m_psoSsaoBlur.Get());   // raw -> blur

		// вернуться к основной подписи: привязки сбросились
		m_commandList->SetGraphicsRootSignature(m_rootSignature.Get());
		m_commandList->SetGraphicsRootConstantBufferView(2, m_lightBuffer->GetGPUVirtualAddress());
	}

	D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = m_msaaRtvHeap->GetCPUDescriptorHandleForHeapStart();
	CD3DX12_CPU_DESCRIPTOR_HANDLE dsvHandle(m_dsvHeap->GetCPUDescriptorHandleForHeapStart());
	m_commandList->OMSetRenderTargets(1, &rtvHandle, FALSE, &dsvHandle);

	const float bgClearColor[] = { 0.01f, 0.01f, 0.01f, 1.0f };   // должен совпадать с cv.Color
	m_commandList->ClearRenderTargetView(rtvHandle, bgClearColor, 0, nullptr);
	m_commandList->ClearDepthStencilView(dsvHandle, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

	// небо: рисуем первым, без глубины
	m_commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_commandList->SetPipelineState(m_pipelineStateSky.Get());
	m_constants.mvp = m_invViewProj;
	m_constants.pulse = 0.0f;
	m_constants.mode = 0.0f;
	m_commandList->SetGraphicsRoot32BitConstants(0, 48, &m_constants, 0);
	m_commandList->DrawInstanced(3, 1, 0, 0);

	m_commandList->SetPipelineState(m_pipelineState.Get());   // вернуть обычный PSO

	m_commandList->IASetVertexBuffers(0, 1, &m_vertexBufferViews);
	m_commandList->IASetIndexBuffer(&m_indexBufferView);

	ID3D12DescriptorHeap* ppHeaps[] = { m_srvHeap.Get() };
	m_commandList->SetDescriptorHeaps(_countof(ppHeaps), ppHeaps);
	m_commandList->SetGraphicsRootDescriptorTable(1, m_srvHeap->GetGPUDescriptorHandleForHeapStart());

	CD3DX12_GPU_DESCRIPTOR_HANDLE ssaoH(m_srvHeap->GetGPUDescriptorHandleForHeapStart(), 4 * MaxTextures, m_srvInc);
	m_commandList->SetGraphicsRootDescriptorTable(3, ssaoH);
	// все объекты сцены: пол, кубы, шары
	for (const SceneObject& o : m_objects)
	{
		// текстура объекта: пара (текстура, карта теней) с номером textureId
		CD3DX12_GPU_DESCRIPTOR_HANDLE pair(m_srvHeap->GetGPUDescriptorHandleForHeapStart(),
			4 * o.mat.textureId, m_srvInc);
		m_commandList->SetGraphicsRootDescriptorTable(1, pair);

		m_constants.mvp = o.mvp;
		m_constants.world = o.world;
		m_constants.pulse = o.mat.pulse;
		m_constants.material = { o.mat.metallic, o.mat.roughness, 0.0f, 0.0f };
		m_commandList->SetGraphicsRoot32BitConstants(0, 44, &m_constants, 0);

		const auto& m = MeshOf(o.meshId);
		m_commandList->DrawIndexedInstanced(m.indexCount, 1, m.firstIndex, m.baseVertex, 0);
	}

	// ореолы и частицы
	if (m_fxVertexCount > 0)
	{
		m_commandList->SetPipelineState(m_pipelineStateGlow.Get());

		m_constants.mvp = m_viewProj;
		m_constants.pulse = 0.0f;
		m_constants.mode = 1.0f;
		m_commandList->SetGraphicsRoot32BitConstants(0, 44, &m_constants, 0);

		m_fxView.SizeInBytes = m_fxVertexCount * sizeof(Vertex);
		m_commandList->IASetVertexBuffers(0, 1, &m_fxView);
		m_commandList->DrawInstanced(m_fxVertexCount, 1, 0, 0);
	}

	CD3DX12_RESOURCE_BARRIER toResolve[2] = {
			CD3DX12_RESOURCE_BARRIER::Transition(m_msaaRT.Get(),
				D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_RESOLVE_SOURCE),
			CD3DX12_RESOURCE_BARRIER::Transition(m_hdrResolved.Get(),
				D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RESOLVE_DEST) };
	m_commandList->ResourceBarrier(2, toResolve);

	m_commandList->ResolveSubresource(m_hdrResolved.Get(), 0, m_msaaRT.Get(), 0, HdrFormat);

	CD3DX12_RESOURCE_BARRIER afterResolve[3] = {
		CD3DX12_RESOURCE_BARRIER::Transition(m_msaaRT.Get(),
			D3D12_RESOURCE_STATE_RESOLVE_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET),
		CD3DX12_RESOURCE_BARRIER::Transition(m_hdrResolved.Get(),
			D3D12_RESOURCE_STATE_RESOLVE_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
		CD3DX12_RESOURCE_BARRIER::Transition(m_renderTargets[m_frameIndex].Get(),
			D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET) };
	m_commandList->ResourceBarrier(3, afterResolve);

	// ---- bloom ----
	const UINT sInc = m_srvInc;   // тот же тип дескрипторов CBV_SRV_UAV
	const UINT rInc = my_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

	m_commandList->SetGraphicsRootSignature(m_postRoot.Get());
	ID3D12DescriptorHeap* ph[] = { m_postSrvHeap.Get() };
	m_commandList->SetDescriptorHeaps(1, ph);
	m_commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	auto pass = [&](ID3D12Resource* dst, UINT rtvSlot, UINT srvSlot,
		ID3D12PipelineState* pso, UINT w, UINT h, PostCB cb)
		{
			CD3DX12_RESOURCE_BARRIER b1 = CD3DX12_RESOURCE_BARRIER::Transition(dst,
				D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
			m_commandList->ResourceBarrier(1, &b1);

			CD3DX12_CPU_DESCRIPTOR_HANDLE rtv(m_bloomRtvHeap->GetCPUDescriptorHandleForHeapStart(), rtvSlot, rInc);
			m_commandList->OMSetRenderTargets(1, &rtv, FALSE, nullptr);

			D3D12_VIEWPORT vp = { 0, 0, (float)w, (float)h, 0.0f, 1.0f };
			D3D12_RECT sc = { 0, 0, (LONG)w, (LONG)h };
			m_commandList->RSSetViewports(1, &vp);
			m_commandList->RSSetScissorRects(1, &sc);

			m_commandList->SetPipelineState(pso);
			m_commandList->SetGraphicsRoot32BitConstants(0, 8, &cb, 0);
			CD3DX12_GPU_DESCRIPTOR_HANDLE src(m_postSrvHeap->GetGPUDescriptorHandleForHeapStart(), srvSlot, sInc);
			m_commandList->SetGraphicsRootDescriptorTable(1, src);
			m_commandList->DrawInstanced(3, 1, 0, 0);

			CD3DX12_RESOURCE_BARRIER b2 = CD3DX12_RESOURCE_BARRIER::Transition(dst,
				D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
			m_commandList->ResourceBarrier(1, &b2);
		};

	const float threshold = 1.5f, knee = 0.5f;

	// 1. порог: HDR-сцена -> A[0]
	pass(m_bloomA[0].Get(), 0, 0, m_psoBright.Get(), m_bloomW[0], m_bloomH[0],
		{ { 1.0f / m_weight, 1.0f / m_height }, { 0, 0 }, threshold, knee, 0.0f, 1.0f });

	// 2. размытие и ступенчатое уменьшение
	for (UINT i = 0; i < BloomLevels; ++i)
	{
		const float tx = 1.0f / m_bloomW[i], ty = 1.0f / m_bloomH[i];
		pass(m_bloomB[i].Get(), BloomLevels + i, 1 + i, m_psoBlur.Get(), m_bloomW[i], m_bloomH[i],
			{ { tx, ty }, { 1, 0 }, 0, 0, 0, 1 });                       // A -> B, горизонталь
		pass(m_bloomA[i].Get(), i, 1 + BloomLevels + i, m_psoBlur.Get(), m_bloomW[i], m_bloomH[i],
			{ { tx, ty }, { 0, 1 }, 0, 0, 0, 1 });                       // B -> A, вертикаль
		if (i + 1 < BloomLevels)
			pass(m_bloomA[i + 1].Get(), i + 1, 1 + i, m_psoCopy.Get(), m_bloomW[i + 1], m_bloomH[i + 1],
				{ { tx, ty }, { 0, 0 }, 0, 0, 0, 1 });                   // A[i] -> A[i+1]
	}

	// ---- tone mapping + bloom: HDR + A[0..3] -> back buffer ----
	CD3DX12_CPU_DESCRIPTOR_HANDLE bbRtv(m_rtvHeap->GetCPUDescriptorHandleForHeapStart(),
		m_frameIndex, m_rtvDescriptorHeapSize);
	m_commandList->OMSetRenderTargets(1, &bbRtv, FALSE, nullptr);
	m_commandList->RSSetViewports(1, &m_viewport);
	m_commandList->RSSetScissorRects(1, &m_scissorRect);

	m_commandList->SetGraphicsRootSignature(m_tonemapRoot.Get());
	m_commandList->SetPipelineState(m_pipelineStateTonemap.Get());
	PostCB tm = { { 0, 0 }, { 0, 0 }, 0, 0, 0.6f, 1.0f };   // intensity 0.6, exposure 1.0
	m_commandList->SetGraphicsRoot32BitConstants(0, 8, &tm, 0);
	m_commandList->SetGraphicsRootDescriptorTable(1, m_postSrvHeap->GetGPUDescriptorHandleForHeapStart());
	m_commandList->DrawInstanced(3, 1, 0, 0);

	CD3DX12_RESOURCE_BARRIER toPresent = CD3DX12_RESOURCE_BARRIER::Transition(
		m_renderTargets[m_frameIndex].Get(),
		D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
	m_commandList->ResourceBarrier(1, &toPresent);

	m_commandList->Close();
}

void Game3::WaitforPreviousFrame()
{
	const UINT64 fence = m_fenceValue;
	m_commandQueue->Signal(m_fence.Get(), fence);
	m_fenceValue++;

	if (m_fence->GetCompletedValue() < fence)
	{
		m_fence->SetEventOnCompletion(fence, m_fenceEvent);
		WaitForSingleObject(m_fenceEvent, INFINITE);
	}
	m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();
}

std::vector<UINT8> Game3::GetTextureData()
{
	const UINT rowPitch = TextureWidth * TexturePixelSize;
	std::vector<UINT8> data(rowPitch * TextureHeight);

	const UINT cell = 16;   // размер клетки в пикселях, 256 / 16 = 16 клеток

	for (UINT y = 0; y < TextureHeight; ++y)
		for (UINT x = 0; x < TextureWidth; ++x)
		{
			UINT i = y * rowPitch + x * TexturePixelSize;
			bool light = ((x / cell) + (y / cell)) % 2 == 0;
			UINT32 c = light ? 0xff : 0x50;
			data[i] = c; data[i + 1] = c; data[i + 2] = c; data[i + 3] = 0xff;
		}
	return data;
}

Game3::Mesh Game3::LoadObj(const std::wstring& path, std::vector<Vertex>& verts, std::vector<UINT32>& idx)
{
	using namespace DirectX;

	std::ifstream file(path);
	if (!file) throw std::runtime_error("OBJ file not found");

	std::vector<XMFLOAT3> pos, nrm;
	std::vector<XMFLOAT2> uvs;

	const UINT baseVertex = (UINT)verts.size();
	const UINT firstIndex = (UINT)idx.size();
	bool needNormals = false;
	std::map<std::tuple<int, int, int>, UINT32> cache;

	auto fix = [](int i, size_t count) { return i > 0 ? i - 1 : (int)count + i; };

	auto getVertex = [&](const std::string& tok) -> UINT32
		{
			int a[3] = { 0, 0, 0 };
			size_t start = 0;
			for (int k = 0; k < 3; ++k)
			{
				size_t slash = tok.find('/', start);
				std::string part = tok.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
				if (!part.empty()) a[k] = std::stoi(part);
				if (slash == std::string::npos) break;
				start = slash + 1;
			}

			auto key = std::make_tuple(a[0], a[1], a[2]);
			auto it = cache.find(key);
			if (it != cache.end()) return it->second;

			int ip = fix(a[0], pos.size());
			if (ip < 0 || ip >= (int)pos.size()) throw std::runtime_error("OBJ: bad vertex index");

			Vertex v{};                                         // <-- обнулено
			v.position = { pos[ip].x, pos[ip].y, -pos[ip].z };
			v.color = { 1.0f, 1.0f, 1.0f, 1.0f };
			v.uv = { 0.0f, 0.0f };
			if (a[1] != 0)
			{
				int it2 = fix(a[1], uvs.size());
				if (it2 < 0 || it2 >= (int)uvs.size()) throw std::runtime_error("OBJ: bad uv index");
				v.uv = { uvs[it2].x, 1.0f - uvs[it2].y };
			}
			if (a[2] != 0)
			{
				int in = fix(a[2], nrm.size());
				if (in < 0 || in >= (int)nrm.size()) throw std::runtime_error("OBJ: bad normal index");
				v.normal = { nrm[in].x, nrm[in].y, -nrm[in].z };
			}
			else needNormals = true;

			UINT32 local = (UINT32)(verts.size() - baseVertex);
			verts.push_back(v);
			cache[key] = local;
			return local;
		};

	std::string line;
	while (std::getline(file, line))
	{
		std::istringstream ss(line);
		std::string tag;
		ss >> tag;
		if (tag == "v") { float x, y, z; ss >> x >> y >> z; pos.push_back({ x, y, z }); }
		else if (tag == "vt") { float u, v;    ss >> u >> v;      uvs.push_back({ u, v }); }
		else if (tag == "vn") { float x, y, z; ss >> x >> y >> z; nrm.push_back({ x, y, z }); }
		else if (tag == "f")
		{
			std::vector<UINT32> face;
			std::string tok;
			while (ss >> tok) face.push_back(getVertex(tok));
			for (size_t i = 1; i + 1 < face.size(); ++i)
			{
				idx.push_back(face[0]);
				idx.push_back(face[i + 1]);                     // <-- порядок развёрнут из-за зеркала Z
				idx.push_back(face[i]);
			}
		}
	}
	if (verts.size() == baseVertex) throw std::runtime_error("OBJ is empty");

	XMFLOAT3 mn = { FLT_MAX, FLT_MAX, FLT_MAX }, mx = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
	for (size_t i = baseVertex; i < verts.size(); ++i)
	{
		const XMFLOAT3& p = verts[i].position;
		mn = { (std::min)(mn.x, p.x), (std::min)(mn.y, p.y), (std::min)(mn.z, p.z) };
		mx = { (std::max)(mx.x, p.x), (std::max)(mx.y, p.y), (std::max)(mx.z, p.z) };
	}
	float ext = (std::max)({ mx.x - mn.x, mx.y - mn.y, mx.z - mn.z });
	if (ext < 1e-6f) ext = 1.0f;
	XMFLOAT3 c = { (mn.x + mx.x) / 2, (mn.y + mx.y) / 2, (mn.z + mx.z) / 2 };
	for (size_t i = baseVertex; i < verts.size(); ++i)
	{
		XMFLOAT3& p = verts[i].position;
		p = { (p.x - c.x) / ext, (p.y - c.y) / ext, (p.z - c.z) / ext };
		m_modelHalf = { (mx.x - mn.x) / ext * 0.5f,
					(mx.y - mn.y) / ext * 0.5f,
					(mx.z - mn.z) / ext * 0.5f };
	}

	if (needNormals)
	{
		for (size_t i = baseVertex; i < verts.size(); ++i) verts[i].normal = { 0, 0, 0 };
		for (size_t i = firstIndex; i + 2 < idx.size(); i += 3)
		{
			Vertex& A = verts[baseVertex + idx[i]];
			Vertex& B = verts[baseVertex + idx[i + 1]];
			Vertex& C = verts[baseVertex + idx[i + 2]];
			XMVECTOR n = XMVector3Cross(XMLoadFloat3(&B.position) - XMLoadFloat3(&A.position),
				XMLoadFloat3(&C.position) - XMLoadFloat3(&A.position));
			for (Vertex* v : { &A, &B, &C })
				XMStoreFloat3(&v->normal, XMLoadFloat3(&v->normal) + n);
		}
		for (size_t i = baseVertex; i < verts.size(); ++i)
			XMStoreFloat3(&verts[i].normal, XMVector3Normalize(XMLoadFloat3(&verts[i].normal)));
	}

	// ---- касательные ----
	{
		const size_t n = verts.size() - baseVertex;
		std::vector<XMVECTOR> tan(n, XMVectorZero()), bit(n, XMVectorZero());

		for (size_t i = firstIndex; i + 2 < idx.size(); i += 3)
		{
			UINT32 ia = idx[i], ib = idx[i + 1], ic = idx[i + 2];
			const Vertex& A = verts[baseVertex + ia];
			const Vertex& B = verts[baseVertex + ib];
			const Vertex& C = verts[baseVertex + ic];

			XMVECTOR e1 = XMLoadFloat3(&B.position) - XMLoadFloat3(&A.position);
			XMVECTOR e2 = XMLoadFloat3(&C.position) - XMLoadFloat3(&A.position);
			float du1 = B.uv.x - A.uv.x, dv1 = B.uv.y - A.uv.y;
			float du2 = C.uv.x - A.uv.x, dv2 = C.uv.y - A.uv.y;
			float det = du1 * dv2 - du2 * dv1;
			if (fabsf(det) < 1e-12f) continue;
			float r = 1.0f / det;

			XMVECTOR T = (e1 * dv2 - e2 * dv1) * r;
			XMVECTOR Bv = (e2 * du1 - e1 * du2) * r;
			for (UINT32 id : { ia, ib, ic }) { tan[id] += T; bit[id] += Bv; }
		}

		for (size_t i = 0; i < n; ++i)
		{
			Vertex& v = verts[baseVertex + i];
			XMVECTOR N = XMLoadFloat3(&v.normal);
			XMVECTOR T = tan[i] - N * XMVector3Dot(N, tan[i]);          // Грам-Шмидт
			if (XMVectorGetX(XMVector3LengthSq(T)) < 1e-12f)            // вырожденный случай
			{
				T = XMVector3Cross(N, XMVectorSet(0, 1, 0, 0));
				if (XMVectorGetX(XMVector3LengthSq(T)) < 1e-12f) T = XMVectorSet(1, 0, 0, 0);
			}
			T = XMVector3Normalize(T);
			float w = XMVectorGetX(XMVector3Dot(XMVector3Cross(N, T), bit[i])) < 0.0f ? -1.0f : 1.0f;
			XMFLOAT3 t3; XMStoreFloat3(&t3, T);
			v.tangent = { t3.x, t3.y, t3.z, w };
		}
	}

	OutputDebugStringA(("OBJ: " + std::to_string(verts.size() - baseVertex) + " вершин, "
		+ std::to_string((idx.size() - firstIndex) / 3) + " треугольников\n").c_str());

	return { (UINT)idx.size() - firstIndex, firstIndex, (INT)baseVertex };
}

void Game3::SetNormalSlot(UINT k, const UINT8* px, int w, int h,
	std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& keepAlive)
{
	Microsoft::WRL::ComPtr<ID3D12Resource> tex, upload;
	CreateTextureWithMips(px, w, h, tex, upload);   // та же функция, что для обычных текстур

	D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
	srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;          // НЕ _SRGB: нормали это данные
	srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srv.Texture2D.MipLevels = (UINT)-1;
	CD3DX12_CPU_DESCRIPTOR_HANDLE slot(m_srvHeap->GetCPUDescriptorHandleForHeapStart(), 4 * k + 2, m_srvInc);
	my_device->CreateShaderResourceView(tex.Get(), &srv, slot);

	m_normalMaps.push_back(tex);
	keepAlive.push_back(upload);
}

std::vector<UINT8> Game3::GetNormalData()
{
	const int W = TextureWidth, H = TextureHeight, cell = 16;
	std::vector<UINT8> data(W * H * 4);

	auto height = [&](int x, int y)
		{
			x = (x % W + W) % W;  y = (y % H + H) % H;
			int dx = x % cell, dy = y % cell;
			int d = (std::min)((std::min)(dx, cell - 1 - dx), (std::min)(dy, cell - 1 - dy));
			return (std::min)(d, 3) / 3.0f;        // у шва 0, внутри клетки 1
		};

	const float strength = 2.0f;
	for (int y = 0; y < H; ++y)
		for (int x = 0; x < W; ++x)
		{
			float hx = height(x + 1, y) - height(x - 1, y);
			float hy = height(x, y + 1) - height(x, y - 1);
			DirectX::XMFLOAT3 n;
			DirectX::XMStoreFloat3(&n, DirectX::XMVector3Normalize(
				DirectX::XMVectorSet(-hx * strength, -hy * strength, 1.0f, 0.0f)));
			UINT8* p = &data[(y * W + x) * 4];
			p[0] = (UINT8)((n.x * 0.5f + 0.5f) * 255.0f);
			p[1] = (UINT8)((n.y * 0.5f + 0.5f) * 255.0f);
			p[2] = (UINT8)((n.z * 0.5f + 0.5f) * 255.0f);
			p[3] = 255;
		}
	return data;
}
void Game3::SetMRSlot(UINT k, const UINT8* px, int w, int h,
	std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& keepAlive)
{
	Microsoft::WRL::ComPtr<ID3D12Resource> tex, upload;
	CreateTextureWithMips(px, w, h, tex, upload, DXGI_FORMAT_R8G8B8A8_UNORM);   // НЕ sRGB

	D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
	srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srv.Texture2D.MipLevels = (UINT)-1;
	CD3DX12_CPU_DESCRIPTOR_HANDLE slot(m_srvHeap->GetCPUDescriptorHandleForHeapStart(), 4 * k + 3, m_srvInc);
	my_device->CreateShaderResourceView(tex.Get(), &srv, slot);

	m_mrMaps.push_back(tex);
	keepAlive.push_back(upload);
}

std::vector<UINT8> Game3::GetMRData()
{
	const int W = TextureWidth, H = TextureHeight, cell = 16;
	std::vector<UINT8> d(W * H * 4);
	for (int y = 0; y < H; ++y)
		for (int x = 0; x < W; ++x)
		{
			bool light = ((x / cell) + (y / cell)) % 2 == 0;
			UINT8* p = &d[(y * W + x) * 4];
			p[0] = 255;                    // R: AO
			p[1] = light ? 70 : 230;       // G: roughness
			p[2] = light ? 255 : 0;        // B: metallic
			p[3] = 255;
		}
	return d;
}

void Game3::CreateSsaoResources()
{
	using namespace DirectX;
	const UINT W = m_weight, H = m_height;
	CD3DX12_HEAP_PROPERTIES hp(D3D12_HEAP_TYPE_DEFAULT);

	auto makeRT = [&](DXGI_FORMAT fmt, const float c[4], Microsoft::WRL::ComPtr<ID3D12Resource>& r)
		{
			D3D12_CLEAR_VALUE cv = {};
			cv.Format = fmt;
			memcpy(cv.Color, c, sizeof(float) * 4);
			CD3DX12_RESOURCE_DESC d = CD3DX12_RESOURCE_DESC::Tex2D(fmt, W, H, 1, 1, 1, 0,
				D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
			my_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d,
				D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &cv, IID_PPV_ARGS(&r));
		};
	const float gclr[4] = { 0, 0, 1, 1000 };   // w = 1000: небо ничего не затеняет
	const float one[4] = { 1, 1, 1, 1 };
	makeRT(HdrFormat, gclr, m_gbuffer);
	makeRT(DXGI_FORMAT_R8_UNORM, one, m_ssaoRaw);
	makeRT(DXGI_FORMAT_R8_UNORM, one, m_ssaoBlur);

	// собственная (не MSAA) глубина prepass
	{
		D3D12_CLEAR_VALUE cv = {};
		cv.Format = DXGI_FORMAT_D32_FLOAT;
		cv.DepthStencil.Depth = 1.0f;
		CD3DX12_RESOURCE_DESC d = CD3DX12_RESOURCE_DESC::Tex2D(DXGI_FORMAT_D32_FLOAT, W, H, 1, 1, 1, 0,
			D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
		my_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d,
			D3D12_RESOURCE_STATE_DEPTH_WRITE, &cv, IID_PPV_ARGS(&m_ssaoDepth));
	}

	// кучи
	D3D12_DESCRIPTOR_HEAP_DESC rh = {};
	rh.NumDescriptors = 3; rh.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
	my_device->CreateDescriptorHeap(&rh, IID_PPV_ARGS(&m_ssaoRtvHeap));

	D3D12_DESCRIPTOR_HEAP_DESC dh = {};
	dh.NumDescriptors = 1; dh.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
	my_device->CreateDescriptorHeap(&dh, IID_PPV_ARGS(&m_ssaoDsvHeap));

	D3D12_DESCRIPTOR_HEAP_DESC sh = {};
	sh.NumDescriptors = 2; sh.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	sh.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
	my_device->CreateDescriptorHeap(&sh, IID_PPV_ARGS(&m_ssaoSrvHeap));

	// RTV: 0 gbuffer, 1 raw, 2 blur
	ID3D12Resource* rts[3] = { m_gbuffer.Get(), m_ssaoRaw.Get(), m_ssaoBlur.Get() };
	for (UINT i = 0; i < 3; ++i)
	{
		CD3DX12_CPU_DESCRIPTOR_HANDLE h(m_ssaoRtvHeap->GetCPUDescriptorHandleForHeapStart(), i, m_rtvDescriptorHeapSize);
		my_device->CreateRenderTargetView(rts[i], nullptr, h);
	}
	my_device->CreateDepthStencilView(m_ssaoDepth.Get(), nullptr, m_ssaoDsvHeap->GetCPUDescriptorHandleForHeapStart());

	auto srv = [&](ID3D12Resource* r, DXGI_FORMAT f, ID3D12DescriptorHeap* heap, UINT slot)
		{
			D3D12_SHADER_RESOURCE_VIEW_DESC s = {};
			s.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
			s.Format = f;
			s.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
			s.Texture2D.MipLevels = 1;
			CD3DX12_CPU_DESCRIPTOR_HANDLE h(heap->GetCPUDescriptorHandleForHeapStart(), slot, m_srvInc);
			my_device->CreateShaderResourceView(r, &s, h);
		};
	srv(m_gbuffer.Get(), HdrFormat, m_ssaoSrvHeap.Get(), 0);
	srv(m_ssaoRaw.Get(), DXGI_FORMAT_R8_UNORM, m_ssaoSrvHeap.Get(), 1);
	srv(m_ssaoBlur.Get(), DXGI_FORMAT_R8_UNORM, m_srvHeap.Get(), 4 * MaxTextures);   // для PSMain (t4)

	// константный буфер + ядро (считается один раз)
	{
		const UINT size = (sizeof(SsaoCB) + 255) & ~255u;
		CD3DX12_HEAP_PROPERTIES up(D3D12_HEAP_TYPE_UPLOAD);
		CD3DX12_RESOURCE_DESC rd = CD3DX12_RESOURCE_DESC::Buffer(size);
		my_device->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &rd,
			D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&m_ssaoCB));
		CD3DX12_RANGE rr(0, 0);
		m_ssaoCB->Map(0, &rr, reinterpret_cast<void**>(&m_ssaoCBMapped));
		memset(m_ssaoCBMapped, 0, sizeof(SsaoCB));

		for (int k = 0; k < 16; ++k)
		{
			XMVECTOR v = XMVector3Normalize(XMVectorSet(Rnd(-1, 1), Rnd(-1, 1), Rnd(0.05f, 1), 0));
			float s = k / 16.0f;
			s = 0.1f + 0.9f * s * s;                        // больше точек возле центра
			v = v * (Rnd(0.2f, 1.0f) * s);
			XMStoreFloat4(&m_ssaoCBMapped->kernel[k], v);
		}
		m_ssaoCBMapped->screen = { (float)W, (float)H, 0, 0 };
	}
}
