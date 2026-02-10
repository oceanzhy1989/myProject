// DrawingCommand.h
// 绘图命令系统 - Command Pattern 实现
// 每个命令封装一次可撤销的画布操作
//
// 设计要点：
//   UE4的RenderTarget绘制是破坏性的（直接修改像素），无法简单逆向操作。
//   因此采用 "快照 + 重放" 混合策略：
//     - 每个命令在执行前保存受影响区域的像素快照
//     - Undo时恢复快照，Redo时重新执行命令
//     - 为降低内存，快照只保存笔画包围盒区域

#pragma once

#include "CoreMinimal.h"
#include "BrushStroke.h"
#include "Engine/TextureRenderTarget2D.h"
#include "UObject/NoExportTypes.h"
#include "DrawingCommand.generated.h"

class UDrawingCanvas;

/**
 * 画布区域像素快照
 * 保存undo前的像素数据，用于恢复
 */
USTRUCT()
struct FCanvasSnapshot
{
    GENERATED_BODY()

    /** 快照区域在RenderTarget上的偏移（像素坐标） */
    UPROPERTY()
    FIntPoint RegionOffset = FIntPoint::ZeroValue;

    /** 快照区域的宽高 */
    UPROPERTY()
    FIntPoint RegionSize = FIntPoint::ZeroValue;

    /** 像素数据（BGRA8格式） */
    TArray<FColor> PixelData;

    /** 是否是全画布快照 */
    UPROPERTY()
    bool bIsFullCanvas = false;

    bool IsValid() const { return PixelData.Num() > 0 && RegionSize.X > 0 && RegionSize.Y > 0; }
};

// ============================================================================
// 命令基类
// ============================================================================

/**
 * 绘图命令基类
 * 所有可撤销的画布操作都继承此类
 */
UCLASS(Abstract)
class UDrawingCommand : public UObject
{
    GENERATED_BODY()

public:
    /** 执行命令（首次执行，需要保存undo快照） */
    virtual void Execute(UDrawingCanvas* Canvas) PURE_VIRTUAL(UDrawingCommand::Execute, );

    /** 撤销命令（恢复执行前的状态） */
    virtual void Undo(UDrawingCanvas* Canvas) PURE_VIRTUAL(UDrawingCommand::Undo, );

    /** 重做命令（重新执行，不需要重新保存快照） */
    virtual void Redo(UDrawingCanvas* Canvas) PURE_VIRTUAL(UDrawingCommand::Redo, );

    /** 获取命令的显示名称（用于UI提示） */
    virtual FString GetDescription() const PURE_VIRTUAL(UDrawingCommand::GetDescription, return TEXT(""););

    /** 获取命令的预估内存占用（字节），用于内存管理 */
    virtual int64 GetMemoryUsage() const { return sizeof(*this) + Snapshot.PixelData.GetAllocatedSize(); }

    /** 命令是否可以与另一个命令合并（用于优化连续相似操作） */
    virtual bool CanMergeWith(const UDrawingCommand* Other) const { return false; }

protected:
    /** 保存指定区域的像素快照 */
    void CaptureSnapshot(UDrawingCanvas* Canvas, const FBox2D& UVBounds);

    /** 保存整个画布快照 */
    void CaptureFullSnapshot(UDrawingCanvas* Canvas);

    /** 从快照恢复像素 */
    void RestoreSnapshot(UDrawingCanvas* Canvas);

    /** 执行前的画布快照 */
    UPROPERTY()
    FCanvasSnapshot Snapshot;
};

// ============================================================================
// 笔画绘制命令
// ============================================================================

/**
 * 笔画绘制命令
 * 封装一次完整的笔画操作（按下→移动→抬起）
 */
UCLASS()
class UStrokeDrawCommand : public UDrawingCommand
{
    GENERATED_BODY()

public:
    void Initialize(const FBrushStroke& InStroke);

    virtual void Execute(UDrawingCanvas* Canvas) override;
    virtual void Undo(UDrawingCanvas* Canvas) override;
    virtual void Redo(UDrawingCanvas* Canvas) override;
    virtual FString GetDescription() const override;
    virtual int64 GetMemoryUsage() const override;

    /** 获取笔画数据（只读） */
    const FBrushStroke& GetStroke() const { return Stroke; }

private:
    /** 将笔画渲染到画布上 */
    void RenderStroke(UDrawingCanvas* Canvas);

    UPROPERTY()
    FBrushStroke Stroke;
};

// ============================================================================
// 画布清除命令
// ============================================================================

/**
 * 清除画布命令
 * 将整个画布填充为指定颜色
 */
UCLASS()
class UClearCanvasCommand : public UDrawingCommand
{
    GENERATED_BODY()

public:
    void Initialize(const FLinearColor& InClearColor = FLinearColor::White);

    virtual void Execute(UDrawingCanvas* Canvas) override;
    virtual void Undo(UDrawingCanvas* Canvas) override;
    virtual void Redo(UDrawingCanvas* Canvas) override;
    virtual FString GetDescription() const override;

private:
    UPROPERTY()
    FLinearColor ClearColor = FLinearColor::White;
};

// ============================================================================
// 填充命令
// ============================================================================

/**
 * 区域填充命令
 * 使用Flood Fill算法填充连通区域
 */
UCLASS()
class UFillCommand : public UDrawingCommand
{
    GENERATED_BODY()

public:
    void Initialize(const FVector2D& InSeedPoint, const FLinearColor& InFillColor, float InTolerance = 0.1f);

    virtual void Execute(UDrawingCanvas* Canvas) override;
    virtual void Undo(UDrawingCanvas* Canvas) override;
    virtual void Redo(UDrawingCanvas* Canvas) override;
    virtual FString GetDescription() const override;

private:
    /** 填充种子点（UV坐标） */
    UPROPERTY()
    FVector2D SeedPoint = FVector2D::ZeroVector;

    /** 填充颜色 */
    UPROPERTY()
    FLinearColor FillColor = FLinearColor::Black;

    /** 颜色容差 */
    UPROPERTY()
    float Tolerance = 0.1f;
};
