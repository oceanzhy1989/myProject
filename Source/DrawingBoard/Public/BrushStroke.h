// BrushStroke.h
// 笔刷笔画数据结构 - 存储单次笔画的所有采样点和笔刷参数
// 用于undo/redo时的笔画重绘

#pragma once

#include "CoreMinimal.h"
#include "BrushStroke.generated.h"

/**
 * 单个笔刷采样点
 * 记录笔画路径上每个点的位置、压力和时间戳
 */
USTRUCT(BlueprintType)
struct FBrushPoint
{
    GENERATED_BODY()

    /** UV空间中的位置 (0-1范围，对应RenderTarget坐标) */
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    FVector2D Position = FVector2D::ZeroVector;

    /** 笔压 (0-1)，用于动态调整笔刷大小和不透明度 */
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    float Pressure = 1.0f;

    /** 采样时间戳(秒)，用于速度相关的笔刷效果 */
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    float Timestamp = 0.0f;

    FBrushPoint() = default;

    FBrushPoint(const FVector2D& InPos, float InPressure, float InTimestamp)
        : Position(InPos), Pressure(InPressure), Timestamp(InTimestamp)
    {}
};

/**
 * 笔刷参数设置
 * 定义笔刷的视觉属性，独立于笔画数据存储
 */
USTRUCT(BlueprintType)
struct FBrushSettings
{
    GENERATED_BODY()

    /** 笔刷基础半径（像素） */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (ClampMin = "1.0", ClampMax = "256.0"))
    float Radius = 10.0f;

    /** 笔刷颜色 */
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    FLinearColor Color = FLinearColor::Black;

    /** 笔刷不透明度 (0-1) */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (ClampMin = "0.0", ClampMax = "1.0"))
    float Opacity = 1.0f;

    /** 笔刷硬度 (0=软边, 1=硬边) */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (ClampMin = "0.0", ClampMax = "1.0"))
    float Hardness = 0.8f;

    /** 用于渲染笔刷的材质实例（支持自定义材质效果） */
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    UMaterialInterface* BrushMaterial = nullptr;

    /** 笔刷纹理遮罩 */
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    UTexture2D* BrushMask = nullptr;

    /** 笔刷间距（相对于半径的比例，越小越平滑但性能开销越大） */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (ClampMin = "0.05", ClampMax = "2.0"))
    float Spacing = 0.25f;

    /** 是否启用压力感应影响大小 */
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    bool bPressureAffectsSize = true;

    /** 是否启用压力感应影响不透明度 */
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    bool bPressureAffectsOpacity = true;
};

/**
 * 完整的笔画数据
 * 记录一次完整的画笔操作（从按下到抬起）
 * 是undo/redo系统的基本操作单元
 */
USTRUCT(BlueprintType)
struct FBrushStroke
{
    GENERATED_BODY()

    /** 笔画唯一ID */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    int32 StrokeId = -1;

    /** 笔画中所有采样点 */
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    TArray<FBrushPoint> Points;

    /** 此笔画使用的笔刷设置（快照，而非引用，保证undo/redo一致性） */
    UPROPERTY(EditAnywhere, BlueprintReadWrite)
    FBrushSettings Settings;

    /** 笔画的包围盒（UV空间），用于局部快照优化 */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    FBox2D BoundingBox = FBox2D(FVector2D::ZeroVector, FVector2D::ZeroVector);

    /** 添加采样点并更新包围盒 */
    void AddPoint(const FBrushPoint& Point)
    {
        Points.Add(Point);
        UpdateBoundingBox(Point.Position);
    }

    /** 获取笔画的总长度（UV空间距离） */
    float GetTotalLength() const
    {
        float Length = 0.0f;
        for (int32 i = 1; i < Points.Num(); ++i)
        {
            Length += FVector2D::Distance(Points[i - 1].Position, Points[i].Position);
        }
        return Length;
    }

    /** 笔画是否有效（至少1个点） */
    bool IsValid() const { return Points.Num() > 0; }

private:
    void UpdateBoundingBox(const FVector2D& Point)
    {
        if (Points.Num() == 1)
        {
            BoundingBox = FBox2D(Point, Point);
        }
        else
        {
            BoundingBox.Min.X = FMath::Min(BoundingBox.Min.X, Point.X);
            BoundingBox.Min.Y = FMath::Min(BoundingBox.Min.Y, Point.Y);
            BoundingBox.Max.X = FMath::Max(BoundingBox.Max.X, Point.X);
            BoundingBox.Max.Y = FMath::Max(BoundingBox.Max.Y, Point.Y);
        }
    }
};
