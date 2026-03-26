// WindowsProject1.cpp : 定义应用程序的入口点。
//

#include "framework.h"
#include "WindowsProject1.h"
#include <math.h>
#include <vector>
#include <algorithm>
#include <time.h>

#define MAX_LOADSTRING 100

// 全局变量:
HINSTANCE hInst;                                // 当前实例
WCHAR szTitle[MAX_LOADSTRING];                  // 标题栏文本
WCHAR szWindowClass[MAX_LOADSTRING];            // 主窗口类名

// 挡板：鼠标沿 X 轴移动，挡板跟随
static int g_paddleX = 0;                      // 挡板左上角 X（客户区坐标）
static int g_paddleY = 0;                      // 挡板左上角 Y（客户区坐标）
static int g_clientW = 0;                     // 客户区宽
static int g_clientH = 0;                     // 客户区高
static const int g_paddleW_Base = 120;       // 挡板基础宽
static const int g_paddleH_Base = 18;        // 挡板基础高
static int g_paddleW = g_paddleW_Base;       // 挡板当前宽（可被道具影响）
static int g_paddleH = g_paddleH_Base;       // 挡板当前高（当前不做变化，但保留接口）

static int ClampInt(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static float ClampFloat(float v, float lo, float hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

// 小球状态
static float g_ballX = 150.0f;               // 球心 X
static float g_ballY = 120.0f;               // 球心 Y
static float g_ballVX = 3.5f;               // 球速度 X（像素/帧）
static float g_ballVY = 2.6f;               // 球速度 Y（像素/帧）
static const float g_ballR_Base = 10.0f;    // 球基础半径
static float g_ballR = g_ballR_Base;         // 球当前半径（可被道具影响）
static const UINT_PTR g_timerId = 1;         // WM_TIMER id

// 游戏状态
enum GameMode
{
    MODE_READY = 0,
    MODE_PLAY = 1,
    MODE_CLEAR = 2,
    MODE_GAMEOVER = 3,
    MODE_WIN = 4
};
static GameMode g_mode = MODE_READY;
static int g_level = 1;
static int g_lives = 3;
static int g_bricksTotal = 0;
static int g_bricksLeft = 0;
static const int g_maxLevel = 5;

// 键盘状态（按下后在 WM_TIMER 里移动挡板）
static bool g_keyLeft = false;
static bool g_keyRight = false;
static bool g_keyUp = false;
static bool g_keyDown = false;

// 道具类型
enum PowerType
{
    PWR_PADDLE_LONG = 1,
    PWR_BALL_BIG = 2,
    PWR_EXTRA_LIFE = 3
};

struct Brick
{
    RECT rc;
    bool alive;
};

struct PowerUp
{
    float x;
    float y;
    float vy;
    int type;
    bool alive;
};

static std::vector<Brick> g_bricks;
static std::vector<PowerUp> g_powers;

// 道具效果定时
static bool g_effectPaddleLong = false;
static bool g_effectBallBig = false;
static DWORD g_effectPaddleLongUntil = 0;
static DWORD g_effectBallBigUntil = 0;

static bool g_randSeeded = false;

static int RandInt(int lo, int hi)
{
    if (hi <= lo) return lo;
    return lo + (rand() % (hi - lo + 1));
}

static float RandFloat(float lo, float hi)
{
    if (hi <= lo) return lo;
    float t = (float)rand() / (float)RAND_MAX;
    return lo + (hi - lo) * t;
}

static void ClampPaddleToClient()
{
    if (g_clientW <= 0 || g_clientH <= 0) return;

    int maxX = g_clientW - g_paddleW;
    if (maxX < 0) maxX = 0;
    g_paddleX = ClampInt(g_paddleX, 0, maxX);

    int maxY = g_clientH - g_paddleH;
    if (maxY < 0) maxY = 0;
    g_paddleY = ClampInt(g_paddleY, 0, maxY);
}

static void ResetPaddleCenter()
{
    if (g_clientW <= 0 || g_clientH <= 0) return;
    g_paddleW = g_paddleW_Base;
    g_paddleH = g_paddleH_Base;
    g_paddleX = (g_clientW - g_paddleW) / 2;
    // Start near bottom for a more "breakout"-like feel.
    g_paddleY = g_clientH - g_paddleH - 40;
    if (g_paddleY < 0) g_paddleY = 0;
    ClampPaddleToClient();
}

static void ResetBall(bool shootUp)
{
    g_ballR = g_ballR_Base;
    if (g_effectBallBig)
    {
        // If effect is active, keep current radius.
        g_ballR = g_ballR_Base * 1.5f;
    }

    g_ballX = (float)(g_paddleX + g_paddleW / 2);
    g_ballY = (float)(g_paddleY - (int)g_ballR - 2);
    if (g_ballY < g_ballR) g_ballY = g_ballR;

    const float baseSpeed = 4.2f;
    g_ballVX = RandFloat(-1.2f, 1.2f);
    if (fabsf(g_ballVX) < 0.3f) g_ballVX = 0.6f;
    if (shootUp)
        g_ballVY = -baseSpeed;
    else
        g_ballVY = baseSpeed;
}

static bool CircleRectHit(float cx, float cy, float r, const RECT& rc, float& closestX, float& closestY, float& dx, float& dy)
{
    closestX = ClampFloat(cx, (float)rc.left, (float)rc.right);
    closestY = ClampFloat(cy, (float)rc.top, (float)rc.bottom);
    dx = cx - closestX;
    dy = cy - closestY;
    return (dx * dx + dy * dy) <= (r * r);
}

static void ReflectFromCircleRect(float closestX, float closestY, float dx, float dy)
{
    // Reflect on the axis with larger delta.
    if (fabsf(dx) > fabsf(dy))
    {
        float sign = (dx >= 0.0f) ? 1.0f : -1.0f;
        g_ballX = closestX + sign * g_ballR;
        g_ballVX = -g_ballVX;
    }
    else
    {
        float sign = (dy >= 0.0f) ? 1.0f : -1.0f;
        g_ballY = closestY + sign * g_ballR;
        g_ballVY = -g_ballVY;
    }
}

static void ClearBricksAndPowers()
{
    g_bricks.clear();
    g_powers.clear();
    g_bricksTotal = 0;
    g_bricksLeft = 0;
}

static void BuildLevel(int level)
{
    ClearBricksAndPowers();
    if (g_clientW <= 0 || g_clientH <= 0) return;

    int rows = 6;
    int cols = 10;
    if (level == 2) { rows = 7; cols = 12; }
    if (level == 3) { rows = 8; cols = 14; }
    if (level >= 4) { rows = 9; cols = 16; }

    const int gapX = 6;
    const int gapY = 6;
    const int brickH = 18;
    const int marginTop = 60;

    // Make sure brick width fits the window.
    int colsTry = cols;
    int brickW = 0;
    while (colsTry > 5)
    {
        int totalW = colsTry * 50 + (colsTry + 1) * gapX;
        if (totalW <= g_clientW) break;
        colsTry--;
    }
    cols = colsTry;
    brickW = (g_clientW - (cols + 1) * gapX) / cols;
    if (brickW < 20) brickW = 20;

    int totalH = rows * brickH + (rows + 1) * gapY;
    if (marginTop + totalH > g_clientH)
        rows = (g_clientH - marginTop - gapY) / (brickH + gapY);
    if (rows < 3) rows = 3;

    int totalBrickW = cols * brickW + (cols + 1) * gapX;
    int startX = (g_clientW - totalBrickW) / 2 + gapX;
    if (startX < gapX) startX = gapX;
    int startY = marginTop;

    for (int r = 0; r < rows; ++r)
    {
        for (int c = 0; c < cols; ++c)
        {
            // Simple pattern per level: create "holes" to make it different.
            bool makeAlive = true;
            if (level >= 2)
            {
                int v = (r + c + level) % 5;
                if (v == 0) makeAlive = false;
            }
            if (!makeAlive) continue;

            Brick b{};
            b.alive = true;
            int x = startX + c * (brickW + gapX);
            int y = startY + r * (brickH + gapY);
            b.rc.left = x;
            b.rc.top = y;
            b.rc.right = x + brickW;
            b.rc.bottom = y + brickH;
            g_bricks.push_back(b);
        }
    }

    g_bricksTotal = (int)g_bricks.size();
    g_bricksLeft = g_bricksTotal;
}

static void AddPower(int type, float x, float y)
{
    PowerUp p{};
    p.alive = true;
    p.type = type;
    p.x = x;
    p.y = y;
    p.vy = 2.6f + (float)(g_level - 1) * 0.35f;
    g_powers.push_back(p);
}

static void SpawnPowerByBrickHit(float spawnX, float spawnY)
{
    // Probability and type are intentionally simple.
    int roll = RandInt(1, 100);
    if (roll > 22) return; // 22% spawn

    int typeRoll = RandInt(1, 100);
    int type = PWR_PADDLE_LONG;
    if (typeRoll <= 40) type = PWR_PADDLE_LONG;
    else if (typeRoll <= 80) type = PWR_BALL_BIG;
    else type = PWR_EXTRA_LIFE;
    AddPower(type, spawnX, spawnY);
}

static void ApplyPower(int type)
{
    if (type == PWR_PADDLE_LONG)
    {
        g_effectPaddleLong = true;
        g_effectPaddleLongUntil = GetTickCount() + 8000;
        g_paddleW = g_paddleW_Base + 70;
        if (g_paddleW > 280) g_paddleW = 280;
        ClampPaddleToClient();
    }
    else if (type == PWR_BALL_BIG)
    {
        g_effectBallBig = true;
        g_effectBallBigUntil = GetTickCount() + 8000;
        g_ballR = g_ballR_Base * 1.5f;
    }
    else if (type == PWR_EXTRA_LIFE)
    {
        g_lives += 1;
        if (g_lives > 9) g_lives = 9;
    }
}

static void UpdateEffects()
{
    DWORD now = GetTickCount();
    if (g_effectPaddleLong && now > g_effectPaddleLongUntil)
    {
        g_effectPaddleLong = false;
        g_paddleW = g_paddleW_Base;
        ClampPaddleToClient();
    }
    if (g_effectBallBig && now > g_effectBallBigUntil)
    {
        g_effectBallBig = false;
        g_ballR = g_ballR_Base;
    }
}

static void StartLevel(int lvl)
{
    g_level = lvl;
    g_mode = MODE_PLAY;
    if (!g_randSeeded)
    {
        srand((unsigned)time(nullptr));
        g_randSeeded = true;
    }

    // Level start: clear temporary effects.
    g_effectPaddleLong = false;
    g_effectBallBig = false;
    g_effectPaddleLongUntil = 0;
    g_effectBallBigUntil = 0;

    ResetPaddleCenter();
    BuildLevel(g_level);
    ResetBall(true);
}

static void ServeFromCurrentPaddle()
{
    // Keep current paddle position and any active effects.
    ResetBall(true);
}

static void LoseOneLife()
{
    g_lives -= 1;
    if (g_lives <= 0)
    {
        g_mode = MODE_GAMEOVER;
        // Stop ball motion while game over.
        g_ballVX = 0.0f;
        g_ballVY = 0.0f;
        return;
    }
    ServeFromCurrentPaddle();
}

static void UpdateGameStep()
{
    UpdateEffects();

    // Keyboard control (additive to mouse positioning).
    float paddleSpeed = 9.0f;
    float mvx = 0.0f;
    float mvy = 0.0f;
    if (g_keyLeft) mvx -= paddleSpeed;
    if (g_keyRight) mvx += paddleSpeed;
    if (g_keyUp) mvy -= paddleSpeed;
    if (g_keyDown) mvy += paddleSpeed;
    if (mvx != 0.0f || mvy != 0.0f)
    {
        g_paddleX += (int)mvx;
        g_paddleY += (int)mvy;
        ClampPaddleToClient();
    }

    // Move ball.
    g_ballX += g_ballVX;
    g_ballY += g_ballVY;

    // Wall bounce.
    if (g_ballX - g_ballR <= 0.0f)
    {
        g_ballX = g_ballR;
        g_ballVX = -g_ballVX;
    }
    else if (g_ballX + g_ballR >= (float)g_clientW)
    {
        g_ballX = (float)(g_clientW) - g_ballR;
        g_ballVX = -g_ballVX;
    }

    if (g_ballY - g_ballR <= 0.0f)
    {
        g_ballY = g_ballR;
        g_ballVY = -g_ballVY;
    }

    // Ball missed: out of bottom -> lose life.
    if (g_ballY - g_ballR > (float)g_clientH)
    {
        LoseOneLife();
        return;
    }

    // Paddle collision.
    RECT paddleRc{};
    paddleRc.left = g_paddleX;
    paddleRc.top = g_paddleY;
    paddleRc.right = g_paddleX + g_paddleW;
    paddleRc.bottom = g_paddleY + g_paddleH;

    float closestX = 0.0f, closestY = 0.0f, dx = 0.0f, dy = 0.0f;
    if (CircleRectHit(g_ballX, g_ballY, g_ballR, paddleRc, closestX, closestY, dx, dy))
    {
        ReflectFromCircleRect(closestX, closestY, dx, dy);
    }

    // Brick collision (one brick per step).
    for (size_t i = 0; i < g_bricks.size(); ++i)
    {
        if (!g_bricks[i].alive) continue;
        if (!CircleRectHit(g_ballX, g_ballY, g_ballR, g_bricks[i].rc, closestX, closestY, dx, dy))
            continue;

        // Reflect.
        ReflectFromCircleRect(closestX, closestY, dx, dy);

        // Destroy brick.
        g_bricks[i].alive = false;
        g_bricksLeft -= 1;
        if (g_bricksLeft < 0) g_bricksLeft = 0;

        // Spawn power-up based on random chance.
        float spawnX = (g_bricks[i].rc.left + g_bricks[i].rc.right) * 0.5f;
        float spawnY = (g_bricks[i].rc.top + g_bricks[i].rc.bottom) * 0.5f;
        SpawnPowerByBrickHit(spawnX, spawnY);
        break;
    }

    if (g_bricksLeft <= 0)
    {
        g_mode = MODE_CLEAR;
        // Freeze ball motion until next level.
        g_ballVX = 0.0f;
        g_ballVY = 0.0f;
    }

    // Update power-ups.
    if (!g_powers.empty())
    {
        RECT paddleRc2{};
        paddleRc2.left = g_paddleX;
        paddleRc2.top = g_paddleY;
        paddleRc2.right = g_paddleX + g_paddleW;
        paddleRc2.bottom = g_paddleY + g_paddleH;

        const int psize = 18;
        for (size_t i = 0; i < g_powers.size(); ++i)
        {
            if (!g_powers[i].alive) continue;
            g_powers[i].y += g_powers[i].vy;

            // Power out of screen.
            if (g_powers[i].y - psize > (float)g_clientH)
            {
                g_powers[i].alive = false;
                continue;
            }

            // Paddle pickup collision (AABB).
            RECT pr{};
            pr.left = (int)(g_powers[i].x - psize / 2);
            pr.top = (int)(g_powers[i].y - psize / 2);
            pr.right = pr.left + psize;
            pr.bottom = pr.top + psize;

            bool hit = !(pr.right < paddleRc2.left || pr.left > paddleRc2.right ||
                          pr.bottom < paddleRc2.top || pr.top > paddleRc2.bottom);
            if (hit)
            {
                ApplyPower(g_powers[i].type);
                g_powers[i].alive = false;
            }
        }
    }
}

static void DrawGame(HWND hWnd, HDC hdc)
{
    RECT rc{};
    GetClientRect(hWnd, &rc);

    // Background
    HBRUSH hbrBg = CreateSolidBrush(RGB(0, 0, 0));
    FillRect(hdc, &rc, hbrBg);
    DeleteObject(hbrBg);

    // Text (top-left)
    wchar_t buf[128];
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(255, 255, 255));
    int bricksCleared = g_bricksTotal - g_bricksLeft;
    if (bricksCleared < 0) bricksCleared = 0;
    wsprintfW(buf, L"Level: %d  Lives: %d  Bricks Cleared: %d  Left: %d", g_level, g_lives, bricksCleared, g_bricksLeft);
    TextOutW(hdc, 12, 8, buf, (int)wcslen(buf));

    if (g_mode == MODE_READY)
    {
        TextOutW(hdc, 12, 30, L"Press Enter to start", (int)wcslen(L"Press Enter to start"));
    }
    else if (g_mode == MODE_CLEAR)
    {
        TextOutW(hdc, 12, 30, L"Level Clear! Press Enter", (int)wcslen(L"Level Clear! Press Enter"));
    }
    else if (g_mode == MODE_GAMEOVER)
    {
        TextOutW(hdc, 12, 30, L"Game Over! Press R to restart", (int)wcslen(L"Game Over! Press R to restart"));
    }
    else if (g_mode == MODE_WIN)
    {
        TextOutW(hdc, 12, 30, L"You Win! Press R to restart", (int)wcslen(L"You Win! Press R to restart"));
    }

    // Bricks
    for (size_t i = 0; i < g_bricks.size(); ++i)
    {
        if (!g_bricks[i].alive) continue;
        // Color based on position.
        int t = (g_bricks[i].rc.top / 10) % 6;
        COLORREF c = RGB(200, 60, 60);
        if (t == 1) c = RGB(60, 200, 60);
        else if (t == 2) c = RGB(60, 120, 220);
        else if (t == 3) c = RGB(210, 190, 60);
        else if (t == 4) c = RGB(170, 80, 210);
        else if (t == 5) c = RGB(80, 200, 200);

        HBRUSH hbr = CreateSolidBrush(c);
        FillRect(hdc, &g_bricks[i].rc, hbr);
        DeleteObject(hbr);

        FrameRect(hdc, &g_bricks[i].rc, (HBRUSH)GetStockObject(WHITE_BRUSH));
    }

    // Powers
    const int psize = 18;
    for (size_t i = 0; i < g_powers.size(); ++i)
    {
        if (!g_powers[i].alive) continue;
        RECT pr{};
        pr.left = (int)(g_powers[i].x - psize / 2);
        pr.top = (int)(g_powers[i].y - psize / 2);
        pr.right = pr.left + psize;
        pr.bottom = pr.top + psize;

        COLORREF c = RGB(255, 255, 255);
        if (g_powers[i].type == PWR_PADDLE_LONG) c = RGB(90, 200, 255);
        else if (g_powers[i].type == PWR_BALL_BIG) c = RGB(255, 160, 60);
        else if (g_powers[i].type == PWR_EXTRA_LIFE) c = RGB(180, 120, 255);

        HBRUSH hbr = CreateSolidBrush(c);
        FillRect(hdc, &pr, hbr);
        DeleteObject(hbr);
        FrameRect(hdc, &pr, (HBRUSH)GetStockObject(WHITE_BRUSH));
    }

    // Paddle
    RECT paddleRc{};
    paddleRc.left = g_paddleX;
    paddleRc.top = g_paddleY;
    paddleRc.right = g_paddleX + g_paddleW;
    paddleRc.bottom = g_paddleY + g_paddleH;
    HBRUSH hbrPaddle = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(hdc, &paddleRc, hbrPaddle);
    DeleteObject(hbrPaddle);

    // Ball
    RECT ballRect{};
    ballRect.left = (int)(g_ballX - g_ballR);
    ballRect.top = (int)(g_ballY - g_ballR);
    ballRect.right = (int)(g_ballX + g_ballR);
    ballRect.bottom = (int)(g_ballY + g_ballR);
    HBRUSH hbrBall = CreateSolidBrush(RGB(255, 220, 0));
    HBRUSH old = (HBRUSH)SelectObject(hdc, hbrBall);
    Ellipse(hdc, ballRect.left, ballRect.top, ballRect.right, ballRect.bottom);
    SelectObject(hdc, old);
    DeleteObject(hbrBall);
}


// 此代码模块中包含的函数的前向声明:
ATOM                MyRegisterClass(HINSTANCE hInstance);
BOOL                InitInstance(HINSTANCE, int);
LRESULT CALLBACK    WndProc(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK    About(HWND, UINT, WPARAM, LPARAM);

int APIENTRY wWinMain(_In_ HINSTANCE hInstance,
                     _In_opt_ HINSTANCE hPrevInstance,
                     _In_ LPWSTR    lpCmdLine,
                     _In_ int       nCmdShow)
{
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);

    // TODO: 在此处放置代码。

    // 初始化全局字符串
    LoadStringW(hInstance, IDS_APP_TITLE, szTitle, MAX_LOADSTRING);
    LoadStringW(hInstance, IDC_WINDOWSPROJECT1, szWindowClass, MAX_LOADSTRING);
    MyRegisterClass(hInstance);

    // 执行应用程序初始化:
    if (!InitInstance (hInstance, nCmdShow))
    {
        return FALSE;
    }

    HACCEL hAccelTable = LoadAccelerators(hInstance, MAKEINTRESOURCE(IDC_WINDOWSPROJECT1));

    MSG msg;

    // 主消息循环:
    while (GetMessage(&msg, nullptr, 0, 0))
    {
        if (!TranslateAccelerator(msg.hwnd, hAccelTable, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }

    return (int) msg.wParam;
}



//
//  函数: MyRegisterClass()
//
//  目标: 注册窗口类。
//
ATOM MyRegisterClass(HINSTANCE hInstance)
{
    WNDCLASSEXW wcex;

    wcex.cbSize = sizeof(WNDCLASSEX);

    wcex.style          = CS_HREDRAW | CS_VREDRAW;
    wcex.lpfnWndProc    = WndProc;
    wcex.cbClsExtra     = 0;
    wcex.cbWndExtra     = 0;
    wcex.hInstance      = hInstance;
    wcex.hIcon          = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_WINDOWSPROJECT1));
    wcex.hCursor        = LoadCursor(nullptr, IDC_ARROW);
    wcex.hbrBackground  = (HBRUSH)(COLOR_WINDOW+1);
    wcex.lpszMenuName   = MAKEINTRESOURCEW(IDC_WINDOWSPROJECT1);
    wcex.lpszClassName  = szWindowClass;
    wcex.hIconSm        = LoadIcon(wcex.hInstance, MAKEINTRESOURCE(IDI_SMALL));

    return RegisterClassExW(&wcex);
}

//
//   函数: InitInstance(HINSTANCE, int)
//
//   目标: 保存实例句柄并创建主窗口
//
//   注释:
//
//        在此函数中，我们在全局变量中保存实例句柄并
//        创建和显示主程序窗口。
//
BOOL InitInstance(HINSTANCE hInstance, int nCmdShow)
{
   hInst = hInstance; // 将实例句柄存储在全局变量中

   HWND hWnd = CreateWindowW(szWindowClass, szTitle, WS_OVERLAPPEDWINDOW,
      CW_USEDEFAULT, 0, CW_USEDEFAULT, 0, nullptr, nullptr, hInstance, nullptr);

   if (!hWnd)
   {
      return FALSE;
   }

   ShowWindow(hWnd, nCmdShow);
   UpdateWindow(hWnd);

   return TRUE;
}

//
//  函数: WndProc(HWND, UINT, WPARAM, LPARAM)
//
//  目标: 处理主窗口的消息。
//
//  WM_COMMAND  - 处理应用程序菜单
//  WM_PAINT    - 绘制主窗口
//  WM_DESTROY  - 发送退出消息并返回
//
//
LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
    case WM_CREATE:
        {
            // Start timer (~60fps)
            SetTimer(hWnd, g_timerId, 16, nullptr);

            // Cache client size
            RECT rc{};
            GetClientRect(hWnd, &rc);
            g_clientW = rc.right - rc.left;
            g_clientH = rc.bottom - rc.top;

            // Ready state
            g_mode = MODE_PLAY;
            g_level = 1;
            g_lives = 3;
            if (!g_randSeeded)
            {
                srand((unsigned)time(nullptr));
                g_randSeeded = true;
            }
            g_effectPaddleLong = false;
            g_effectBallBig = false;
            g_effectPaddleLongUntil = 0;
            g_effectBallBigUntil = 0;
            g_keyLeft = g_keyRight = g_keyUp = g_keyDown = false;

            ResetPaddleCenter();
            BuildLevel(1);
            ResetBall(true);
            return 0;
        }

    case WM_COMMAND:
        {
            int wmId = LOWORD(wParam);
            // 分析菜单选择:
            switch (wmId)
            {
            case IDM_ABOUT:
                DialogBox(hInst, MAKEINTRESOURCE(IDD_ABOUTBOX), hWnd, About);
                break;
            case IDM_EXIT:
                DestroyWindow(hWnd);
                break;
            default:
                return DefWindowProc(hWnd, message, wParam, lParam);
            }
        }
        break;
    case WM_KEYDOWN:
        {
            const WPARAM key = wParam;
            if (key == VK_LEFT) g_keyLeft = true;
            else if (key == VK_RIGHT) g_keyRight = true;
            else if (key == VK_UP) g_keyUp = true;
            else if (key == VK_DOWN) g_keyDown = true;
            else if (key == VK_ESCAPE)
            {
                DestroyWindow(hWnd);
                return 0;
            }
            else if (key == VK_RETURN)
            {
                if (g_mode == MODE_READY)
                {
                    g_lives = 3;
                    StartLevel(1);
                }
                else if (g_mode == MODE_CLEAR)
                {
                    if (g_level < g_maxLevel)
                    {
                        StartLevel(g_level + 1);
                    }
                    else
                    {
                        g_mode = MODE_WIN;
                        g_ballVX = 0.0f;
                        g_ballVY = 0.0f;
                    }
                }
                else if (g_mode == MODE_GAMEOVER || g_mode == MODE_WIN)
                {
                    g_lives = 3;
                    g_level = 1;
                    g_mode = MODE_READY;
                    g_effectPaddleLong = false;
                    g_effectBallBig = false;
                    g_effectPaddleLongUntil = 0;
                    g_effectBallBigUntil = 0;
                    ResetPaddleCenter();
                    BuildLevel(1);
                    ResetBall(true);
                    g_ballVX = 0.0f;
                    g_ballVY = 0.0f;
                }

                InvalidateRect(hWnd, nullptr, FALSE);
                return 0;
            }
            else if (key == 'R' || key == 'r')
            {
                g_lives = 3;
                g_level = 1;
                g_mode = MODE_READY;
                g_effectPaddleLong = false;
                g_effectBallBig = false;
                g_effectPaddleLongUntil = 0;
                g_effectBallBigUntil = 0;
                ResetPaddleCenter();
                BuildLevel(1);
                ResetBall(true);
                g_ballVX = 0.0f;
                g_ballVY = 0.0f;
                InvalidateRect(hWnd, nullptr, FALSE);
                return 0;
            }
            return 0;
        }
        break;
    case WM_KEYUP:
        {
            const WPARAM key = wParam;
            if (key == VK_LEFT) g_keyLeft = false;
            else if (key == VK_RIGHT) g_keyRight = false;
            else if (key == VK_UP) g_keyUp = false;
            else if (key == VK_DOWN) g_keyDown = false;
            return 0;
        }
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        {
            // 记录客户区大小，用来限制挡板范围
            RECT rc{};
            GetClientRect(hWnd, &rc);
            g_clientW = rc.right - rc.left;
            g_clientH = rc.bottom - rc.top;
            ClampPaddleToClient();

            // If not actively playing, keep the displayed layout consistent.
            if (g_mode == MODE_READY || g_mode == MODE_CLEAR || g_mode == MODE_GAMEOVER || g_mode == MODE_WIN)
            {
                BuildLevel(g_level);
                ResetBall(true);
                g_ballVX = 0.0f;
                g_ballVY = 0.0f;
            }
        }
        break;
    case WM_TIMER:
        {
            if (g_clientW <= 0 || g_clientH <= 0)
                break;

            if (g_mode == MODE_PLAY)
            {
                UpdateGameStep();
            }

            InvalidateRect(hWnd, nullptr, FALSE);
        }
        break;
    case WM_MOUSEMOVE:
        {
            // 鼠标移动时更新挡板 X/Y（上下左右都跟随）
            if (g_clientW <= 0)
                break;

            // 使用 LOWORD(lParam) 取 X（等价于 GET_X_LPARAM）
            const int mouseX = (int)(short)LOWORD(lParam);
            const int mouseY = (int)(short)HIWORD(lParam);

            int maxX = g_clientW - g_paddleW;
            if (maxX < 0) maxX = 0;

            int newPaddleX = mouseX - g_paddleW / 2;
            g_paddleX = ClampInt(newPaddleX, 0, maxX);

            int maxY = g_clientH - g_paddleH;
            if (maxY < 0) maxY = 0;
            int newPaddleY = mouseY - g_paddleH / 2;
            g_paddleY = ClampInt(newPaddleY, 0, maxY);

            InvalidateRect(hWnd, nullptr, FALSE); // 触发重绘
        }
        break;
    case WM_PAINT:
        {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hWnd, &ps);
            DrawGame(hWnd, hdc);

            EndPaint(hWnd, &ps);
        }
        break;
    case WM_DESTROY:
        KillTimer(hWnd, g_timerId);
        PostQuitMessage(0);
        break;
    default:
        return DefWindowProc(hWnd, message, wParam, lParam);
    }
    return 0;
}

// “关于”框的消息处理程序。
INT_PTR CALLBACK About(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(lParam);
    switch (message)
    {
    case WM_INITDIALOG:
        return (INT_PTR)TRUE;

    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)
        {
            EndDialog(hDlg, LOWORD(wParam));
            return (INT_PTR)TRUE;
        }
        break;
    }
    return (INT_PTR)FALSE;
}
