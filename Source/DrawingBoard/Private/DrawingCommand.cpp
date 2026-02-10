// DrawingCommand.cpp
// 绘图命令的具体实现

#include "DrawingCommand.h"
#include "DrawingCanvas.h"
#include "Engine/Canvas.h"
#include "Kismet/KismetRenderingLibrary.h"

// ============================================================================
// UDrawingCommand 基类实现
// ============================================================================

void UDrawingCommand::CaptureSnapshot(UDrawingCanvas* Canvas, const FBox2D& UVBounds)
{
    if (!Canvas) return;

    UTextureRenderTarget2D* RT = Canvas->GetRenderTarget();
    if (!RT) return;

    const int32 RTWidth = RT->SizeX;
    const int32 RTHeight = RT->SizeY;

    // 将UV包围盒扩展一个笔刷半径的余量，并转换为像素坐标
    const float Padding = 0.05f; // 5%余量
    int32 X0 = FMath::Clamp(FMath::FloorToInt((UVBounds.Min.X - Padding) * RTWidth), 0, RTWidth - 1);
    int32 Y0 = FMath::Clamp(FMath::FloorToInt((UVBounds.Min.Y - Padding) * RTHeight), 0, RTHeight - 1);
    int32 X1 = FMath::Clamp(FMath::CeilToInt((UVBounds.Max.X + Padding) * RTWidth), 0, RTWidth);
    int32 Y1 = FMath::Clamp(FMath::CeilToInt((UVBounds.Max.Y + Padding) * RTHeight), 0, RTHeight);

    int32 RegionW = X1 - X0;
    int32 RegionH = Y1 - Y0;

    // 如果区域过大（超过总面积50%），直接保存全画布快照
    if (RegionW * RegionH > RTWidth * RTHeight / 2)
    {
        CaptureFullSnapshot(Canvas);
        return;
    }

    Snapshot.RegionOffset = FIntPoint(X0, Y0);
    Snapshot.RegionSize = FIntPoint(RegionW, RegionH);
    Snapshot.bIsFullCanvas = false;

    // 读取RenderTarget指定区域的像素
    Canvas->ReadPixelsFromRegion(Snapshot.PixelData, X0, Y0, RegionW, RegionH);
}

void UDrawingCommand::CaptureFullSnapshot(UDrawingCanvas* Canvas)
{
    if (!Canvas) return;

    UTextureRenderTarget2D* RT = Canvas->GetRenderTarget();
    if (!RT) return;

    Snapshot.RegionOffset = FIntPoint::ZeroValue;
    Snapshot.RegionSize = FIntPoint(RT->SizeX, RT->SizeY);
    Snapshot.bIsFullCanvas = true;

    Canvas->ReadAllPixels(Snapshot.PixelData);
}

void UDrawingCommand::RestoreSnapshot(UDrawingCanvas* Canvas)
{
    if (!Canvas || !Snapshot.IsValid()) return;

    if (Snapshot.bIsFullCanvas)
    {
        Canvas->WriteAllPixels(Snapshot.PixelData);
    }
    else
    {
        Canvas->WritePixelsToRegion(
            Snapshot.PixelData,
            Snapshot.RegionOffset.X,
            Snapshot.RegionOffset.Y,
            Snapshot.RegionSize.X,
            Snapshot.RegionSize.Y
        );
    }
}

// ============================================================================
// UStrokeDrawCommand 实现
// ============================================================================

void UStrokeDrawCommand::Initialize(const FBrushStroke& InStroke)
{
    Stroke = InStroke;
}

void UStrokeDrawCommand::Execute(UDrawingCanvas* Canvas)
{
    if (!Canvas || !Stroke.IsValid()) return;

    // 首次执行：以笔画包围盒为范围保存快照
    FBox2D ExpandedBounds = Stroke.BoundingBox;
    // 用笔刷半径扩展包围盒（转换为UV空间）
    float RadiusUV = Stroke.Settings.Radius / Canvas->GetCanvasResolution();
    ExpandedBounds.Min -= FVector2D(RadiusUV, RadiusUV);
    ExpandedBounds.Max += FVector2D(RadiusUV, RadiusUV);

    CaptureSnapshot(Canvas, ExpandedBounds);

    // 执行绘制
    RenderStroke(Canvas);
}

void UStrokeDrawCommand::Undo(UDrawingCanvas* Canvas)
{
    RestoreSnapshot(Canvas);
}

void UStrokeDrawCommand::Redo(UDrawingCanvas* Canvas)
{
    // Redo时重新绘制笔画（快照已在Execute时保存，无需重新保存）
    RenderStroke(Canvas);
}

FString UStrokeDrawCommand::GetDescription() const
{
    return FString::Printf(TEXT("笔画绘制 (ID:%d, %d点)"), Stroke.StrokeId, Stroke.Points.Num());
}

int64 UStrokeDrawCommand::GetMemoryUsage() const
{
    int64 Size = Super::GetMemoryUsage();
    Size += Stroke.Points.GetAllocatedSize();
    return Size;
}

void UStrokeDrawCommand::RenderStroke(UDrawingCanvas* Canvas)
{
    if (!Canvas || !Stroke.IsValid()) return;

    const FBrushSettings& Settings = Stroke.Settings;
    UTextureRenderTarget2D* RT = Canvas->GetRenderTarget();
    if (!RT) return;

    // 获取或创建动态材质实例
    UMaterialInstanceDynamic* BrushMID = Canvas->GetOrCreateBrushMID(Settings.BrushMaterial);
    if (!BrushMID) return;

    // 设置材质参数
    BrushMID->SetVectorParameterValue(TEXT("BrushColor"), Settings.Color);
    BrushMID->SetScalarParameterValue(TEXT("BrushOpacity"), Settings.Opacity);
    BrushMID->SetScalarParameterValue(TEXT("BrushHardness"), Settings.Hardness);

    if (Settings.BrushMask)
    {
        BrushMID->SetTextureParameterValue(TEXT("BrushMask"), Settings.BrushMask);
    }

    // 沿笔画路径，按间距插值绘制笔刷印章
    UCanvas* DrawCanvas = nullptr;
    FVector2D CanvasSize;
    FDrawToRenderTargetContext RenderContext;

    UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(
        Canvas->GetWorld(), RT, DrawCanvas, CanvasSize, RenderContext);

    if (DrawCanvas)
    {
        float AccumulatedDistance = 0.0f;
        const float StampSpacing = Settings.Radius * Settings.Spacing * 2.0f;

        for (int32 i = 0; i < Stroke.Points.Num(); ++i)
        {
            const FBrushPoint& CurrentPoint = Stroke.Points[i];

            if (i == 0)
            {
                // 第一个点直接绘制
                DrawBrushStamp(Canvas, DrawCanvas, CanvasSize, CurrentPoint, Settings, BrushMID);
                continue;
            }

            const FBrushPoint& PrevPoint = Stroke.Points[i - 1];
            float SegmentLength = FVector2D::Distance(
                PrevPoint.Position * CanvasSize,
                CurrentPoint.Position * CanvasSize);

            // 沿线段按间距插值绘制笔刷印章
            while (AccumulatedDistance < SegmentLength)
            {
                float Alpha = AccumulatedDistance / SegmentLength;

                FBrushPoint InterpPoint;
                InterpPoint.Position = FMath::Lerp(PrevPoint.Position, CurrentPoint.Position, Alpha);
                InterpPoint.Pressure = FMath::Lerp(PrevPoint.Pressure, CurrentPoint.Pressure, Alpha);

                DrawBrushStamp(Canvas, DrawCanvas, CanvasSize, InterpPoint, Settings, BrushMID);

                AccumulatedDistance += StampSpacing;
            }
            AccumulatedDistance -= SegmentLength;
        }
    }

    UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(Canvas->GetWorld(), RenderContext);
}

// 静态辅助函数：绘制单个笔刷印章
static void DrawBrushStamp(
    UDrawingCanvas* Canvas,
    UCanvas* DrawCanvas,
    const FVector2D& CanvasSize,
    const FBrushPoint& Point,
    const FBrushSettings& Settings,
    UMaterialInstanceDynamic* BrushMID)
{
    float EffectiveRadius = Settings.Radius;
    float EffectiveOpacity = Settings.Opacity;

    // 应用压力感应
    if (Settings.bPressureAffectsSize)
    {
        EffectiveRadius *= Point.Pressure;
    }
    if (Settings.bPressureAffectsOpacity)
    {
        EffectiveOpacity *= Point.Pressure;
    }

    // 更新材质的动态参数
    BrushMID->SetScalarParameterValue(TEXT("BrushOpacity"), EffectiveOpacity);

    // 计算屏幕空间的绘制位置
    FVector2D ScreenPos = Point.Position * CanvasSize;

    // 通过材质绘制笔刷印章（利用UE4的Canvas材质渲染能力）
    FVector2D StampSize(EffectiveRadius * 2.0f, EffectiveRadius * 2.0f);
    FVector2D StampPos = ScreenPos - FVector2D(EffectiveRadius, EffectiveRadius);

    DrawCanvas->K2_DrawMaterial(
        BrushMID,
        StampPos,
        StampSize,
        FVector2D::ZeroVector   // UV坐标偏移
    );
}

// ============================================================================
// UClearCanvasCommand 实现
// ============================================================================

void UClearCanvasCommand::Initialize(const FLinearColor& InClearColor)
{
    ClearColor = InClearColor;
}

void UClearCanvasCommand::Execute(UDrawingCanvas* Canvas)
{
    if (!Canvas) return;

    // 清除前保存整个画布的快照
    CaptureFullSnapshot(Canvas);

    UTextureRenderTarget2D* RT = Canvas->GetRenderTarget();
    if (RT)
    {
        UKismetRenderingLibrary::ClearRenderTarget2D(Canvas->GetWorld(), RT, ClearColor);
    }
}

void UClearCanvasCommand::Undo(UDrawingCanvas* Canvas)
{
    RestoreSnapshot(Canvas);
}

void UClearCanvasCommand::Redo(UDrawingCanvas* Canvas)
{
    if (!Canvas) return;
    UTextureRenderTarget2D* RT = Canvas->GetRenderTarget();
    if (RT)
    {
        UKismetRenderingLibrary::ClearRenderTarget2D(Canvas->GetWorld(), RT, ClearColor);
    }
}

FString UClearCanvasCommand::GetDescription() const
{
    return TEXT("清除画布");
}

// ============================================================================
// UFillCommand 实现
// ============================================================================

void UFillCommand::Initialize(const FVector2D& InSeedPoint, const FLinearColor& InFillColor, float InTolerance)
{
    SeedPoint = InSeedPoint;
    FillColor = InFillColor;
    Tolerance = InTolerance;
}

void UFillCommand::Execute(UDrawingCanvas* Canvas)
{
    if (!Canvas) return;

    // 填充操作影响范围不确定，保存全画布快照
    CaptureFullSnapshot(Canvas);

    Canvas->FloodFill(SeedPoint, FillColor, Tolerance);
}

void UFillCommand::Undo(UDrawingCanvas* Canvas)
{
    RestoreSnapshot(Canvas);
}

void UFillCommand::Redo(UDrawingCanvas* Canvas)
{
    if (!Canvas) return;
    Canvas->FloodFill(SeedPoint, FillColor, Tolerance);
}

FString UFillCommand::GetDescription() const
{
    return TEXT("区域填充");
}
