// DrawingCanvas.cpp
// 绘图画布组件实现

#include "DrawingCanvas.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "TextureResource.h"
#include "RHICommandList.h"

UDrawingCanvas::UDrawingCanvas()
{
    PrimaryComponentTick.bCanEverTick = false;
}

void UDrawingCanvas::BeginPlay()
{
    Super::BeginPlay();
    InitializeCanvas();
}

void UDrawingCanvas::BeginDestroy()
{
    BrushMIDCache.Empty();
    RenderTarget = nullptr;
    StagingTexture = nullptr;
    Super::BeginDestroy();
}

// ============================================================================
// 初始化
// ============================================================================

void UDrawingCanvas::InitializeCanvas()
{
    // 创建 RenderTarget
    RenderTarget = NewObject<UTextureRenderTarget2D>(this);
    RenderTarget->InitAutoFormat(CanvasResolution, CanvasResolution);
    RenderTarget->ClearColor = BackgroundColor;
    RenderTarget->bAutoGenerateMips = false;
    RenderTarget->UpdateResourceImmediate(true);

    // 初始化为背景色
    ClearCanvas();

    UE_LOG(LogTemp, Log, TEXT("画布初始化完成: %dx%d"), CanvasResolution, CanvasResolution);
}

void UDrawingCanvas::ClearCanvas()
{
    if (RenderTarget && GetWorld())
    {
        UKismetRenderingLibrary::ClearRenderTarget2D(GetWorld(), RenderTarget, BackgroundColor);
        OnCanvasUpdated.Broadcast();
    }
}

// ============================================================================
// 像素读取
// ============================================================================

bool UDrawingCanvas::ReadPixelsFromRegion(TArray<FColor>& OutPixels, int32 X, int32 Y, int32 Width, int32 Height)
{
    if (!RenderTarget || Width <= 0 || Height <= 0)
    {
        return false;
    }

    // 先读取整个RT，然后提取子区域
    // (UE4的RenderTarget API不直接支持区域读取，
    //  对于大画布可通过RHI层实现更高效的区域读取)
    TArray<FColor> FullPixels;
    if (!ReadAllPixels(FullPixels))
    {
        return false;
    }

    const int32 RTWidth = RenderTarget->SizeX;

    OutPixels.SetNumUninitialized(Width * Height);

    for (int32 Row = 0; Row < Height; ++Row)
    {
        int32 SrcIndex = (Y + Row) * RTWidth + X;
        int32 DstIndex = Row * Width;

        FMemory::Memcpy(
            &OutPixels[DstIndex],
            &FullPixels[SrcIndex],
            Width * sizeof(FColor)
        );
    }

    return true;
}

bool UDrawingCanvas::ReadAllPixels(TArray<FColor>& OutPixels)
{
    if (!RenderTarget) return false;

    FTextureRenderTargetResource* RTResource = RenderTarget->GameThread_GetRenderTargetResource();
    if (!RTResource) return false;

    // 使用RHI读取像素（在渲染线程执行）
    FReadSurfaceDataFlags ReadFlags(RCM_UNorm);
    return RTResource->ReadPixels(OutPixels, ReadFlags);
}

// ============================================================================
// 像素写入
// ============================================================================

void UDrawingCanvas::WritePixelsToRegion(const TArray<FColor>& InPixels, int32 X, int32 Y, int32 Width, int32 Height)
{
    if (!RenderTarget || InPixels.Num() != Width * Height)
    {
        UE_LOG(LogTemp, Warning, TEXT("WritePixelsToRegion: 无效参数"));
        return;
    }

    // 策略：创建临时Texture2D，填充像素数据，然后通过DrawTexture写回到RenderTarget
    EnsureStagingTexture(Width, Height);
    if (!StagingTexture) return;

    // 写入像素到 StagingTexture
    FTexture2DMipMap& Mip = StagingTexture->PlatformData->Mips[0];
    void* MipData = Mip.BulkData.Lock(LOCK_READ_WRITE);
    FMemory::Memcpy(MipData, InPixels.GetData(), InPixels.Num() * sizeof(FColor));
    Mip.BulkData.Unlock();
    StagingTexture->UpdateResource();

    // 通过Canvas将StagingTexture绘制到RenderTarget的指定位置
    UCanvas* DrawCanvas = nullptr;
    FVector2D CanvasSize;
    FDrawToRenderTargetContext RenderContext;

    UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(
        GetWorld(), RenderTarget, DrawCanvas, CanvasSize, RenderContext);

    if (DrawCanvas)
    {
        // 绘制staging texture到指定区域
        DrawCanvas->K2_DrawTexture(
            StagingTexture,
            FVector2D(X, Y),           // 屏幕位置
            FVector2D(Width, Height),   // 尺寸
            FVector2D::ZeroVector,      // UV起点
            FVector2D(1.0f, 1.0f),      // UV尺寸
            FLinearColor::White,        // 色调
            BLEND_Opaque                // 不透明覆盖（恢复快照必须完全覆盖）
        );
    }

    UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(GetWorld(), RenderContext);

    OnCanvasUpdated.Broadcast();
}

void UDrawingCanvas::WriteAllPixels(const TArray<FColor>& InPixels)
{
    if (!RenderTarget) return;

    const int32 RTWidth = RenderTarget->SizeX;
    const int32 RTHeight = RenderTarget->SizeY;

    if (InPixels.Num() != RTWidth * RTHeight)
    {
        UE_LOG(LogTemp, Warning, TEXT("WriteAllPixels: 像素数量不匹配 (期望 %d, 实际 %d)"),
            RTWidth * RTHeight, InPixels.Num());
        return;
    }

    WritePixelsToRegion(InPixels, 0, 0, RTWidth, RTHeight);
}

void UDrawingCanvas::EnsureStagingTexture(int32 Width, int32 Height)
{
    // 如果已有的StagingTexture尺寸不匹配，重新创建
    if (StagingTexture && (StagingTexture->GetSizeX() != Width || StagingTexture->GetSizeY() != Height))
    {
        StagingTexture = nullptr;
    }

    if (!StagingTexture)
    {
        StagingTexture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
        StagingTexture->UpdateResource();
    }
}

// ============================================================================
// 材质管理
// ============================================================================

UMaterialInstanceDynamic* UDrawingCanvas::GetOrCreateBrushMID(UMaterialInterface* BaseMaterial)
{
    // 如果未指定材质，使用默认材质
    UMaterialInterface* Material = BaseMaterial ? BaseMaterial : DefaultBrushMaterial;
    if (!Material)
    {
        UE_LOG(LogTemp, Warning, TEXT("GetOrCreateBrushMID: 未指定笔刷材质，也无默认材质"));
        return nullptr;
    }

    // 查找缓存
    if (UMaterialInstanceDynamic** Found = BrushMIDCache.Find(Material))
    {
        return *Found;
    }

    // 创建新的动态材质实例
    UMaterialInstanceDynamic* NewMID = UMaterialInstanceDynamic::Create(Material, this);
    BrushMIDCache.Add(Material, NewMID);

    return NewMID;
}

// ============================================================================
// Flood Fill
// ============================================================================

void UDrawingCanvas::FloodFill(const FVector2D& SeedPointUV, const FLinearColor& FillColor, float Tolerance)
{
    if (!RenderTarget) return;

    const int32 RTWidth = RenderTarget->SizeX;
    const int32 RTHeight = RenderTarget->SizeY;

    // 读取所有像素
    TArray<FColor> Pixels;
    if (!ReadAllPixels(Pixels)) return;

    // 转换UV到像素坐标
    int32 SeedX = FMath::Clamp(FMath::FloorToInt(SeedPointUV.X * RTWidth), 0, RTWidth - 1);
    int32 SeedY = FMath::Clamp(FMath::FloorToInt(SeedPointUV.Y * RTHeight), 0, RTHeight - 1);

    FColor TargetColor = Pixels[SeedY * RTWidth + SeedX];
    FColor NewColor = FillColor.ToFColor(true);

    // 如果目标色和填充色相同则跳过
    if (TargetColor == NewColor) return;

    // 颜色匹配阈值
    int32 ToleranceInt = FMath::Clamp(FMath::FloorToInt(Tolerance * 255.0f), 0, 255);

    auto ColorMatches = [&](const FColor& A, const FColor& B) -> bool
    {
        return FMath::Abs((int32)A.R - (int32)B.R) <= ToleranceInt
            && FMath::Abs((int32)A.G - (int32)B.G) <= ToleranceInt
            && FMath::Abs((int32)A.B - (int32)B.B) <= ToleranceInt;
    };

    // Scanline Flood Fill算法（比递归版本更高效，不会栈溢出）
    TArray<FIntPoint> Stack;
    Stack.Reserve(1024);
    Stack.Add(FIntPoint(SeedX, SeedY));

    TBitArray<> Visited(false, RTWidth * RTHeight);

    while (Stack.Num() > 0)
    {
        FIntPoint Pt = Stack.Pop(false);

        if (Pt.X < 0 || Pt.X >= RTWidth || Pt.Y < 0 || Pt.Y >= RTHeight)
            continue;

        int32 Idx = Pt.Y * RTWidth + Pt.X;
        if (Visited[Idx])
            continue;

        if (!ColorMatches(Pixels[Idx], TargetColor))
            continue;

        Visited[Idx] = true;
        Pixels[Idx] = NewColor;

        Stack.Add(FIntPoint(Pt.X + 1, Pt.Y));
        Stack.Add(FIntPoint(Pt.X - 1, Pt.Y));
        Stack.Add(FIntPoint(Pt.X, Pt.Y + 1));
        Stack.Add(FIntPoint(Pt.X, Pt.Y - 1));
    }

    // 写回
    WriteAllPixels(Pixels);
}
