#pragma comment(linker, "/entry:WinMainCRTStartup /subsystem:console")
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <stdio.h>
#include <timeapi.h>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "winmm.lib")

// --- 구조체 정의 ---
struct Vertex {
    float x, y, z;
    float r, g, b, a;
};

// [보완] GPU로 위치 값만 보낼 상수 버퍼 구조체 (16바이트 정렬 필요)
struct ConstantBuffer {
    float offsetX;
    float offsetY;
    float padding[2];
};

// --- 전역 변수 ---
ID3D11Device* g_pd3dDevice = nullptr;
ID3D11DeviceContext* g_pImmediateContext = nullptr;
IDXGISwapChain* g_pSwapChain = nullptr;
ID3D11RenderTargetView* g_pRenderTargetView = nullptr;
ID3D11Buffer* g_pConstantBuffer = nullptr; // 보완된 상수 버퍼

float g_PosX = 0.0f;
float g_PosY = 0.0f;
float g_MoveSpeed = 1.5f;
int g_KeyState[256] = { 0 };

void MoveCursorToTop() {
    COORD pos = { 0, 0 };
    SetConsoleCursorPosition(GetStdHandle(STD_OUTPUT_HANDLE), pos);
}

// [보완] 셰이더에서 Offset 값을 받아 위치를 계산하도록 수정
const char* shaderSource = R"(
cbuffer ConstantBuffer : register(b0) {
    float offsetX;
    float offsetY;
};
struct VS_INPUT { float3 pos : POSITION; float4 col : COLOR; };
struct PS_INPUT { float4 pos : SV_POSITION; float4 col : COLOR; };
PS_INPUT VS(VS_INPUT input) {
    PS_INPUT output;
    output.pos = float4(input.pos.x + offsetX, input.pos.y + offsetY, input.pos.z, 1.0f);
    output.col = input.col;
    return output;
}
float4 PS(PS_INPUT input) : SV_Target { return input.col; }
)";

LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_KEYDOWN: if (wParam < 256) g_KeyState[wParam] = 1; break;
    case WM_KEYUP:   if (wParam < 256) g_KeyState[wParam] = 0; break;
    case WM_DESTROY: PostQuitMessage(0); break;
    default: return DefWindowProc(hWnd, message, wParam, lParam);
    }
    return 0;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    timeBeginPeriod(1);

    WNDCLASSEX wcex = { sizeof(WNDCLASSEX), CS_HREDRAW | CS_VREDRAW, WndProc, 0, 0, hInstance,
                        nullptr, LoadCursor(nullptr, IDC_ARROW), nullptr, nullptr, L"DX11_Presentation", nullptr };
    RegisterClassEx(&wcex);

    RECT rc = { 0, 0, 600, 600 };
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);

    HWND hWnd = CreateWindow(L"DX11_Presentation", L"DX11 Optimized - Symmetric Hexagram", WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT,
        rc.right - rc.left, rc.bottom - rc.top,
        nullptr, nullptr, hInstance, nullptr);
    ShowWindow(hWnd, nCmdShow);

    DXGI_SWAP_CHAIN_DESC sd = {};
    sd.BufferCount = 1; sd.BufferDesc.Width = 600; sd.BufferDesc.Height = 600;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hWnd; sd.SampleDesc.Count = 1; sd.Windowed = TRUE;

    D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
        D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice, nullptr, &g_pImmediateContext);

    ID3D11Texture2D* pBackBuffer = nullptr;
    g_pSwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&pBackBuffer);
    g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_pRenderTargetView);
    pBackBuffer->Release();

    ID3DBlob* vsBlob, * psBlob;
    D3DCompile(shaderSource, strlen(shaderSource), nullptr, nullptr, nullptr, "VS", "vs_4_0", 0, 0, &vsBlob, nullptr);
    D3DCompile(shaderSource, strlen(shaderSource), nullptr, nullptr, nullptr, "PS", "ps_4_0", 0, 0, &psBlob, nullptr);
    ID3D11VertexShader* vShader; ID3D11PixelShader* pShader;
    g_pd3dDevice->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vShader);
    g_pd3dDevice->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &pShader);

    D3D11_INPUT_ELEMENT_DESC layout[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    ID3D11InputLayout* pInputLayout;
    g_pd3dDevice->CreateInputLayout(layout, 2, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &pInputLayout);

    // [보완] 정점 데이터를 GPU 전용 버퍼(IMMUTABLE)로 생성 (성능 최상)
    Vertex vertices[] = {
        {  0.0f,  0.6f, 0.5f, 1,0,0,1 }, {  0.5f, -0.3f, 0.5f, 0,1,0,1 }, { -0.5f, -0.3f, 0.5f, 0,0,1,1 },
        {  0.0f, -0.6f, 0.5f, 1,1,1,1 }, { -0.5f,  0.3f, 0.5f, 1,1,1,1 }, {  0.5f,  0.3f, 0.5f, 1,1,1,1 },
    };
    D3D11_BUFFER_DESC bd = { sizeof(vertices), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0 };
    D3D11_SUBRESOURCE_DATA initData = { vertices, 0, 0 };
    ID3D11Buffer* pVBuffer;
    g_pd3dDevice->CreateBuffer(&bd, &initData, &pVBuffer);

    // [보완] 상수 버퍼 생성 (위치 정보 전송용)
    D3D11_BUFFER_DESC cbd = { sizeof(ConstantBuffer), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 };
    g_pd3dDevice->CreateBuffer(&cbd, nullptr, &g_pConstantBuffer);

    LARGE_INTEGER freq, prevTime, currTime;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&prevTime);

    const float targetFrameTime = 1.0f / 45.0f;
    float monitorTimer = 0;
    float lastFPS = 0;

    MSG msg = { 0 };
    while (WM_QUIT != msg.message) {
        if (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        else {
            float deltaTime;
            while (true) {
                QueryPerformanceCounter(&currTime);
                deltaTime = (float)(currTime.QuadPart - prevTime.QuadPart) / freq.QuadPart;
                if (deltaTime >= targetFrameTime) break;
                // [보완] CPU 휴식 유도 (CPU 점유율 급감)
                if ((targetFrameTime - deltaTime) * 1000.0f > 1.0f) Sleep(1);
            }
            prevTime = currTime;

            if (g_KeyState['A']) g_PosX -= g_MoveSpeed * deltaTime;
            if (g_KeyState['D']) g_PosX += g_MoveSpeed * deltaTime;
            if (g_KeyState['W']) g_PosY += g_MoveSpeed * deltaTime;
            if (g_KeyState['S']) g_PosY -= g_MoveSpeed * deltaTime;

            if (g_PosX < -0.5f) g_PosX = -0.5f; if (g_PosX > 0.5f)  g_PosX = 0.5f;
            if (g_PosY < -0.4f) g_PosY = -0.4f; if (g_PosY > 0.4f)  g_PosY = 0.4f;

            // [보완] GPU로 위치 값만 업데이트 (UpdateSubresource보다 빠름)
            D3D11_MAPPED_SUBRESOURCE mappedResource;
            g_pImmediateContext->Map(g_pConstantBuffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedResource);
            ConstantBuffer* cb = (ConstantBuffer*)mappedResource.pData;
            cb->offsetX = g_PosX;
            cb->offsetY = g_PosY;
            g_pImmediateContext->Unmap(g_pConstantBuffer, 0);

            float clearColor[] = { 0.1f, 0.1f, 0.1f, 1.0f };
            g_pImmediateContext->ClearRenderTargetView(g_pRenderTargetView, clearColor);

            g_pImmediateContext->OMSetRenderTargets(1, &g_pRenderTargetView, nullptr);
            D3D11_VIEWPORT vp = { 0, 0, 600, 600, 0.0f, 1.0f };
            g_pImmediateContext->RSSetViewports(1, &vp);
            g_pImmediateContext->IASetInputLayout(pInputLayout);
            UINT stride = sizeof(Vertex), offset = 0;
            g_pImmediateContext->IASetVertexBuffers(0, 1, &pVBuffer, &stride, &offset);
            g_pImmediateContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

            // 상수 버퍼 연결
            g_pImmediateContext->VSSetConstantBuffers(0, 1, &g_pConstantBuffer);
            g_pImmediateContext->VSSetShader(vShader, nullptr, 0);
            g_pImmediateContext->PSSetShader(pShader, nullptr, 0);
            g_pImmediateContext->Draw(6, 0);

            g_pSwapChain->Present(1, 0); // VSync를 켜서 모니터와 동기화 (선택 사항)

            MoveCursorToTop();
            printf("==========================================\n");
            printf("    OPTIMIZED DX11 ENGINE MONITOR        \n");
            printf("==========================================\n");
            printf(" [DeltaTime] : %10.6f seconds (Live) \n", deltaTime);

            monitorTimer += deltaTime;
            if (monitorTimer >= 1.0f) {
                lastFPS = 1.0f / deltaTime;
                monitorTimer = 0;
            }
            printf(" [Live FPS ] : %10.2f / 45.00       \n", lastFPS);
            printf(" [Position ] : X: %4.2f, Y: %4.2f     \n", g_PosX, g_PosY);
            printf("==========================================\n");
        }
    }

    timeEndPeriod(1);
    if (g_pConstantBuffer) g_pConstantBuffer->Release();
    if (pVBuffer) pVBuffer->Release(); if (pInputLayout) pInputLayout->Release();
    if (vShader) vShader->Release(); if (pShader) pShader->Release();
    if (g_pRenderTargetView) g_pRenderTargetView->Release();
    if (g_pSwapChain) g_pSwapChain->Release();
    if (g_pd3dDevice) g_pd3dDevice->Release();

    return (int)msg.wParam;
}