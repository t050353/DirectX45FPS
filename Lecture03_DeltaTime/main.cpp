#pragma comment(linker, "/entry:WinMainCRTStartup /subsystem:console")
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <stdio.h>
#include <timeapi.h> // timeBeginPeriod 사용을 위해 추가

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "winmm.lib") // 타이머 정밀도 설정용 라이브러리

// --- 전역 변수 및 구조체 (기존 유지) ---
ID3D11Device* g_pd3dDevice = nullptr;
ID3D11DeviceContext* g_pImmediateContext = nullptr;
IDXGISwapChain* g_pSwapChain = nullptr;
ID3D11RenderTargetView* g_pRenderTargetView = nullptr;

float g_PosX = 0.0f;
int g_KeyState[256] = { 0 };

struct Vertex {
    float x, y, z;
    float r, g, b, a;
};

const char* shaderSource = R"(
struct VS_INPUT { float3 pos : POSITION; float4 col : COLOR; };
struct PS_INPUT { float4 pos : SV_POSITION; float4 col : COLOR; };
PS_INPUT VS(VS_INPUT input) {
    PS_INPUT output;
    output.pos = float4(input.pos, 1.0f);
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
    // [시스템 설정] 윈도우 타이머 정밀도를 1ms로 강제 상향 (CPU 휴식의 정확도 상승)
    timeBeginPeriod(1);

    // 1. 윈도우 초기화
    WNDCLASSEX wcex = { sizeof(WNDCLASSEX), CS_HREDRAW | CS_VREDRAW, WndProc, 0, 0, hInstance,
                        nullptr, LoadCursor(nullptr, IDC_ARROW), nullptr, nullptr, L"DX11_Hybrid_Loop", nullptr };
    RegisterClassEx(&wcex);
    HWND hWnd = CreateWindow(L"DX11_Hybrid_Loop", L"DX11 45 FPS (Hybrid Sleep)", WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 800, 600, nullptr, nullptr, hInstance, nullptr);
    ShowWindow(hWnd, nCmdShow);

    // 2. DX11 초기화 (스왑 체인 등)
    DXGI_SWAP_CHAIN_DESC sd = {};
    sd.BufferCount = 1; sd.BufferDesc.Width = 800; sd.BufferDesc.Height = 600;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hWnd; sd.SampleDesc.Count = 1; sd.Windowed = TRUE;

    D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
        D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice, nullptr, &g_pImmediateContext);

    ID3D11Texture2D* pBackBuffer = nullptr;
    g_pSwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&pBackBuffer);
    g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_pRenderTargetView);
    pBackBuffer->Release();

    // 셰이더 및 버퍼 설정 (삼각형 데이터 등)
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
    ID3D11Buffer* pVBuffer;
    D3D11_BUFFER_DESC bd = { sizeof(Vertex) * 6, D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0 };
    g_pd3dDevice->CreateBuffer(&bd, nullptr, &pVBuffer);

    // --- [FPS 및 시간 제어 변수] ---
    LARGE_INTEGER freq, start, end;
    QueryPerformanceFrequency(&freq);

    const double targetFPS = 45.0;
    const double targetFrameTime = 1.0 / targetFPS; // 약 0.02222초

    double totalTime = 0.0;
    int frameCount = 0;
    bool isFirstFrame = true;

    // 4. 게임 루프
    MSG msg = { 0 };
    while (WM_QUIT != msg.message) {
        if (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        else {
            // [A] 프레임 시작 시간 기록
            QueryPerformanceCounter(&start);

            // --- 1. Update ---
            if (g_KeyState['A']) g_PosX -= 0.02f;
            if (g_KeyState['D']) g_PosX += 0.02f;
            if (g_PosX < -0.5f) g_PosX = -0.5f;
            if (g_PosX > 0.5f)  g_PosX = 0.5f;

            // --- 2. Render ---
            float clearColor[] = { 0.1f, 0.1f, 0.1f, 1.0f };
            g_pImmediateContext->ClearRenderTargetView(g_pRenderTargetView, clearColor);

            Vertex vertices[] = {
                {  0.0f + g_PosX,  0.5f, 0.5f, 1,0,0,1 }, {  0.5f + g_PosX, -0.5f, 0.5f, 0,1,0,1 }, { -0.5f + g_PosX, -0.5f, 0.5f, 0,0,1,1 },
                {  0.0f + g_PosX, -0.7f, 0.5f, 1,1,1,1 }, { -0.5f + g_PosX,  0.3f, 0.5f, 1,1,1,1 }, {  0.5f + g_PosX,  0.3f, 0.5f, 1,1,1,1 },
            };
            g_pImmediateContext->UpdateSubresource(pVBuffer, 0, nullptr, vertices, 0, 0);
            g_pImmediateContext->OMSetRenderTargets(1, &g_pRenderTargetView, nullptr);
            D3D11_VIEWPORT vp = { 0, 0, 800, 600, 0.0f, 1.0f };
            g_pImmediateContext->RSSetViewports(1, &vp);
            g_pImmediateContext->IASetInputLayout(pInputLayout);
            UINT stride = sizeof(Vertex), offset = 0;
            g_pImmediateContext->IASetVertexBuffers(0, 1, &pVBuffer, &stride, &offset);
            g_pImmediateContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            g_pImmediateContext->VSSetShader(vShader, nullptr, 0);
            g_pImmediateContext->PSSetShader(pShader, nullptr, 0);
            g_pImmediateContext->Draw(6, 0);

            g_pSwapChain->Present(0, 0);

            // [핵심] 3. 효율적인 하이브리드 대기 (Efficiency & Precision)
            double elapsed = 0.0;
            while (true) {
                QueryPerformanceCounter(&end);
                elapsed = (double)(end.QuadPart - start.QuadPart) / freq.QuadPart;

                if (elapsed >= targetFrameTime) break; // 목표 시간 도달 시 탈출

                // 남은 시간이 2ms 이상이면 CPU를 쉬게 함(Sleep)
                // 남은 시간이 2ms 미만이면 정밀도를 위해 미친듯이 시계를 봄(Busy-Wait)
                double timeLeft = targetFrameTime - elapsed;
                if (timeLeft > 0.002) {
                    Sleep(1);
                }
            }

            // [C] 측정 및 통계
            double frameDuration = elapsed;
            if (isFirstFrame) { isFirstFrame = false; }
            else { totalTime += frameDuration; frameCount++; }

            static double titleTimer = 0;
            titleTimer += frameDuration;
            if (titleTimer >= 1.0) {
                wchar_t title[100];
                swprintf_s(title, L"DX11 Hybrid - Live FPS: %.2f", (double)frameCount / totalTime);
                SetWindowText(hWnd, title);
                titleTimer = 0;
            }
        }
    }

    // 종료 시 타이머 설정 해제 및 자원 해제
    timeEndPeriod(1);
    if (pVBuffer) pVBuffer->Release(); if (pInputLayout) pInputLayout->Release();
    if (vShader) vShader->Release(); if (pShader) pShader->Release();
    if (g_pRenderTargetView) g_pRenderTargetView->Release();
    if (g_pSwapChain) g_pSwapChain->Release();
    if (g_pd3dDevice) g_pd3dDevice->Release();

    return (int)msg.wParam;
}