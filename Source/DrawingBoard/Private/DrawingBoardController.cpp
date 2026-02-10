// DrawingBoardController.cpp
// 画图板控制器实现 - 用户输入 → Command → History 的完整流程

#include "DrawingBoardController.h"
#include "Engine/World.h"
#include "GameFramework/PlayerInput.h"

ADrawingBoardController::ADrawingBoardController()
{
    PrimaryActorTick.bCanEverTick = true;

    // 默认笔刷设置
    CurrentBrushSettings.Radius = 10.0f;
    CurrentBrushSettings.Color = FLinearColor::Black;
    CurrentBrushSettings.Opacity = 1.0f;
    CurrentBrushSettings.Hardness = 0.8f;
    CurrentBrushSettings.Spacing = 0.25f;
}

void ADrawingBoardController::BeginPlay()
{
    Super::BeginPlay();

    // 显示鼠标光标（画图板需要可见光标）
    bShowMouseCursor = true;
    bEnableClickEvents = true;

    // 创建History管理器
    History = NewObject<UDrawingHistory>(this);

    // 如果Canvas已关联，初始化History
    if (Canvas)
    {
        History->Initialize(Canvas);
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("DrawingBoardController: Canvas未关联，请在编辑器中设置"));
    }
}

// ============================================================================
// 输入绑定
// ============================================================================

void ADrawingBoardController::SetupInputComponent()
{
    Super::SetupInputComponent();

    if (!InputComponent) return;

    // 鼠标左键：绘制
    InputComponent->BindAction("DrawPress", IE_Pressed, this, &ADrawingBoardController::OnMousePressed);
    InputComponent->BindAction("DrawPress", IE_Released, this, &ADrawingBoardController::OnMouseReleased);

    // Ctrl+Z / Ctrl+Y：Undo/Redo
    InputComponent->BindAction("Undo", IE_Pressed, this, &ADrawingBoardController::OnUndoPressed);
    InputComponent->BindAction("Redo", IE_Pressed, this, &ADrawingBoardController::OnRedoPressed);
}

// ============================================================================
// Tick - 持续采集笔画点
// ============================================================================

void ADrawingBoardController::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);

    if (!bIsDrawing || !Canvas) return;

    // 获取当前鼠标位置
    float MouseX, MouseY;
    if (!GetMousePosition(MouseX, MouseY)) return;

    FVector2D CanvasUV;
    if (ScreenToCanvasUV(FVector2D(MouseX, MouseY), CanvasUV))
    {
        UpdateStroke(CanvasUV);
    }
}

// ============================================================================
// 输入处理
// ============================================================================

void ADrawingBoardController::OnMousePressed()
{
    if (!Canvas) return;

    float MouseX, MouseY;
    if (!GetMousePosition(MouseX, MouseY)) return;

    FVector2D CanvasUV;
    if (!ScreenToCanvasUV(FVector2D(MouseX, MouseY), CanvasUV)) return;

    switch (CurrentTool)
    {
    case EDrawingTool::Brush:
    case EDrawingTool::Eraser:
        BeginStroke(CanvasUV);
        break;
    case EDrawingTool::Fill:
        PerformFill(CanvasUV);
        break;
    }
}

void ADrawingBoardController::OnMouseReleased()
{
    if (bIsDrawing)
    {
        EndStroke();
    }
}

void ADrawingBoardController::OnUndoPressed()
{
    // 如果正在绘制，取消当前笔画而不是执行undo
    if (bIsDrawing)
    {
        CancelStroke();
    }
    else
    {
        RequestUndo();
    }
}

void ADrawingBoardController::OnRedoPressed()
{
    if (!bIsDrawing)
    {
        RequestRedo();
    }
}

// ============================================================================
// Undo/Redo 公共接口
// ============================================================================

void ADrawingBoardController::RequestUndo()
{
    if (History && History->CanUndo())
    {
        History->Undo();
        UE_LOG(LogTemp, Log, TEXT("Undo 执行成功"));
    }
}

void ADrawingBoardController::RequestRedo()
{
    if (History && History->CanRedo())
    {
        History->Redo();
        UE_LOG(LogTemp, Log, TEXT("Redo 执行成功"));
    }
}

void ADrawingBoardController::RequestClearCanvas()
{
    if (!Canvas || !History) return;

    UClearCanvasCommand* ClearCmd = NewObject<UClearCanvasCommand>(this);
    ClearCmd->Initialize(Canvas->BackgroundColor);
    History->ExecuteCommand(ClearCmd);
}

// ============================================================================
// 笔画生命周期
// ============================================================================

void ADrawingBoardController::BeginStroke(const FVector2D& CanvasUV)
{
    bIsDrawing = true;
    DrawStartTime = GetWorld()->GetTimeSeconds();

    // 初始化新笔画
    CurrentStroke = FBrushStroke();
    CurrentStroke.StrokeId = NextStrokeId++;

    // 快照当前笔刷设置
    CurrentStroke.Settings = CurrentBrushSettings;

    // 橡皮擦模式：使用画布背景色、不透明度为1、硬边
    if (CurrentTool == EDrawingTool::Eraser)
    {
        CurrentStroke.Settings.Color = Canvas->BackgroundColor;
        CurrentStroke.Settings.Opacity = 1.0f;
    }

    // 添加第一个点
    FBrushPoint FirstPoint(CanvasUV, 1.0f, 0.0f);
    CurrentStroke.AddPoint(FirstPoint);

    UE_LOG(LogTemp, Verbose, TEXT("笔画开始: ID=%d, UV=(%.3f, %.3f)"),
        CurrentStroke.StrokeId, CanvasUV.X, CanvasUV.Y);
}

void ADrawingBoardController::UpdateStroke(const FVector2D& CanvasUV)
{
    if (!bIsDrawing) return;

    // 计算与上一个点的距离，避免过于密集的采样
    if (CurrentStroke.Points.Num() > 0)
    {
        const FVector2D& LastPos = CurrentStroke.Points.Last().Position;
        float MinDistance = CurrentBrushSettings.Spacing * CurrentBrushSettings.Radius / Canvas->GetCanvasResolution();

        if (FVector2D::Distance(LastPos, CanvasUV) < MinDistance * 0.5f)
        {
            return; // 距离太近，跳过
        }
    }

    float ElapsedTime = GetWorld()->GetTimeSeconds() - DrawStartTime;
    FBrushPoint NewPoint(CanvasUV, 1.0f, ElapsedTime);
    CurrentStroke.AddPoint(NewPoint);
}

void ADrawingBoardController::EndStroke()
{
    if (!bIsDrawing) return;
    bIsDrawing = false;

    if (!CurrentStroke.IsValid() || !Canvas || !History)
    {
        return;
    }

    // 创建笔画绘制命令并提交到History
    UStrokeDrawCommand* StrokeCmd = NewObject<UStrokeDrawCommand>(this);
    StrokeCmd->Initialize(CurrentStroke);
    History->ExecuteCommand(StrokeCmd);

    UE_LOG(LogTemp, Log, TEXT("笔画完成: ID=%d, 共%d个采样点"),
        CurrentStroke.StrokeId, CurrentStroke.Points.Num());

    // 清空当前笔画
    CurrentStroke = FBrushStroke();
}

void ADrawingBoardController::CancelStroke()
{
    if (!bIsDrawing) return;

    bIsDrawing = false;
    CurrentStroke = FBrushStroke();

    UE_LOG(LogTemp, Log, TEXT("笔画已取消"));
}

void ADrawingBoardController::PerformFill(const FVector2D& CanvasUV)
{
    if (!Canvas || !History) return;

    UFillCommand* FillCmd = NewObject<UFillCommand>(this);
    FillCmd->Initialize(CanvasUV, CurrentBrushSettings.Color, 0.1f);
    History->ExecuteCommand(FillCmd);
}

// ============================================================================
// 坐标转换
// ============================================================================

bool ADrawingBoardController::ScreenToCanvasUV(const FVector2D& ScreenPos, FVector2D& OutUV) const
{
    if (!Canvas) return false;

    // 简化实现：假设画布占满整个视口
    // 实际项目中需要根据画布在场景中的位置进行射线检测
    int32 ViewportX, ViewportY;
    GetViewportSize(ViewportX, ViewportY);

    if (ViewportX <= 0 || ViewportY <= 0) return false;

    OutUV.X = FMath::Clamp(ScreenPos.X / ViewportX, 0.0f, 1.0f);
    OutUV.Y = FMath::Clamp(ScreenPos.Y / ViewportY, 0.0f, 1.0f);

    return true;
}
