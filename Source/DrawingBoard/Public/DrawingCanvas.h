// DrawingCanvas.h
// 绘图画布组件 - 封装 UTextureRenderTarget2D 的绘制操作
//
// 职责：
//   1. 管理 RenderTarget（创建、清除、像素读写）
//   2. 管理笔刷动态材质实例
//   3. 提供像素级读写接口（供Undo快照使用）
//   4. 封装UE4材质渲染到RenderTarget的底层操作

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "DrawingCanvas.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnCanvasUpdated);

/**
 * 绘图画布组件
 * 附加到Actor上，管理用于绘画的RenderTarget
 */
UCLASS(ClassGroup=(Drawing), meta=(BlueprintSpawnableComponent))
class UDrawingCanvas : public UActorComponent
{
    GENERATED_BODY()

public:
    UDrawingCanvas();

    // ========================================================================
    // 生命周期
    // ========================================================================

    virtual void BeginPlay() override;
    virtual void BeginDestroy() override;

    // ========================================================================
    // 初始化与配置
    // ========================================================================

    /** 画布分辨率（宽=高，正方形画布） */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Canvas",
        meta = (ClampMin = "128", ClampMax = "8192"))
    int32 CanvasResolution = 2048;

    /** 画布背景色 */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Canvas")
    FLinearColor BackgroundColor = FLinearColor::White;

    /** 默认笔刷材质（必须包含 BrushColor, BrushOpacity, BrushHardness, BrushMask 参数） */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Canvas")
    UMaterialInterface* DefaultBrushMaterial = nullptr;

    /** 创建/重建画布 */
    UFUNCTION(BlueprintCallable, Category = "Canvas")
    void InitializeCanvas();

    /** 清除画布为背景色 */
    UFUNCTION(BlueprintCallable, Category = "Canvas")
    void ClearCanvas();

    // ========================================================================
    // RenderTarget 访问
    // ========================================================================

    /** 获取RenderTarget */
    UFUNCTION(BlueprintPure, Category = "Canvas")
    UTextureRenderTarget2D* GetRenderTarget() const { return RenderTarget; }

    /** 获取画布分辨率 */
    UFUNCTION(BlueprintPure, Category = "Canvas")
    float GetCanvasResolution() const { return static_cast<float>(CanvasResolution); }

    // ========================================================================
    // 像素读写（供Undo/Redo快照系统使用）
    // ========================================================================

    /**
     * 读取RenderTarget指定区域的像素
     * @param OutPixels  输出像素数据
     * @param X, Y       区域左上角坐标
     * @param Width, Height  区域尺寸
     * @return 是否成功
     */
    UFUNCTION(BlueprintCallable, Category = "Canvas|Pixels")
    bool ReadPixelsFromRegion(TArray<FColor>& OutPixels, int32 X, int32 Y, int32 Width, int32 Height);

    /** 读取整个RenderTarget的像素 */
    UFUNCTION(BlueprintCallable, Category = "Canvas|Pixels")
    bool ReadAllPixels(TArray<FColor>& OutPixels);

    /**
     * 将像素数据写回RenderTarget指定区域
     * @param InPixels   输入像素数据
     * @param X, Y       区域左上角坐标
     * @param Width, Height  区域尺寸
     */
    UFUNCTION(BlueprintCallable, Category = "Canvas|Pixels")
    void WritePixelsToRegion(const TArray<FColor>& InPixels, int32 X, int32 Y, int32 Width, int32 Height);

    /** 将像素数据写回整个RenderTarget */
    UFUNCTION(BlueprintCallable, Category = "Canvas|Pixels")
    void WriteAllPixels(const TArray<FColor>& InPixels);

    // ========================================================================
    // 材质管理
    // ========================================================================

    /**
     * 获取或创建笔刷动态材质实例
     * 使用缓存避免重复创建
     */
    UFUNCTION(BlueprintCallable, Category = "Canvas|Material")
    UMaterialInstanceDynamic* GetOrCreateBrushMID(UMaterialInterface* BaseMaterial);

    // ========================================================================
    // 绘制辅助操作
    // ========================================================================

    /** Flood Fill 填充操作 */
    UFUNCTION(BlueprintCallable, Category = "Canvas|Drawing")
    void FloodFill(const FVector2D& SeedPointUV, const FLinearColor& FillColor, float Tolerance = 0.1f);

    // ========================================================================
    // 事件
    // ========================================================================

    /** 画布内容更新时广播 */
    UPROPERTY(BlueprintAssignable, Category = "Canvas")
    FOnCanvasUpdated OnCanvasUpdated;

private:
    /** 画布使用的 RenderTarget */
    UPROPERTY(Transient)
    UTextureRenderTarget2D* RenderTarget = nullptr;

    /** 动态材质实例缓存 (BaseMaterial -> DynamicInstance) */
    UPROPERTY(Transient)
    TMap<UMaterialInterface*, UMaterialInstanceDynamic*> BrushMIDCache;

    /**
     * 中间纹理，用于区域像素写回
     * RenderTarget不支持直接写入子区域像素，
     * 需要通过中间Texture2D + DrawMaterial写回
     */
    UPROPERTY(Transient)
    UTexture2D* StagingTexture = nullptr;

    /** 确保StagingTexture已创建且尺寸匹配 */
    void EnsureStagingTexture(int32 Width, int32 Height);
};
