// DrawingBoardController.h
// 画图板控制器 - 用户交互层
//
// 职责：
//   1. 处理鼠标/触摸输入，收集笔画数据
//   2. 协调 DrawingCanvas 和 DrawingHistory
//   3. 处理键盘快捷键（Ctrl+Z/Ctrl+Y）
//   4. 提供Blueprint可调用的接口

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "BrushStroke.h"
#include "DrawingCanvas.h"
#include "DrawingHistory.h"
#include "DrawingCommand.h"
#include "DrawingBoardController.generated.h"

/** 画板工具类型 */
UENUM(BlueprintType)
enum class EDrawingTool : uint8
{
    Brush       UMETA(DisplayName = "笔刷"),
    Eraser      UMETA(DisplayName = "橡皮擦"),
    Fill        UMETA(DisplayName = "填充"),
};

/**
 * 画图板玩家控制器
 * 处理所有用户输入并将操作转化为Command
 */
UCLASS()
class ADrawingBoardController : public APlayerController
{
    GENERATED_BODY()

public:
    ADrawingBoardController();

    virtual void BeginPlay() override;
    virtual void SetupInputComponent() override;
    virtual void Tick(float DeltaTime) override;

    // ========================================================================
    // 组件引用
    // ========================================================================

    /** 画布组件（需要在场景中放置并关联） */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DrawingBoard")
    UDrawingCanvas* Canvas = nullptr;

    /** 历史管理器 */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "DrawingBoard")
    UDrawingHistory* History = nullptr;

    // ========================================================================
    // 笔刷设置
    // ========================================================================

    /** 当前笔刷设置 */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DrawingBoard|Brush")
    FBrushSettings CurrentBrushSettings;

    /** 当前使用的工具 */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DrawingBoard|Tool")
    EDrawingTool CurrentTool = EDrawingTool::Brush;

    // ========================================================================
    // Undo/Redo 接口 （供UI按钮和快捷键调用）
    // ========================================================================

    /** 撤销 */
    UFUNCTION(BlueprintCallable, Category = "DrawingBoard|History")
    void RequestUndo();

    /** 重做 */
    UFUNCTION(BlueprintCallable, Category = "DrawingBoard|History")
    void RequestRedo();

    /** 清除画布（生成一个可撤销的清除命令） */
    UFUNCTION(BlueprintCallable, Category = "DrawingBoard|Drawing")
    void RequestClearCanvas();

    // ========================================================================
    // 状态查询（供UI绑定）
    // ========================================================================

    UFUNCTION(BlueprintPure, Category = "DrawingBoard|History")
    bool CanUndo() const { return History && History->CanUndo(); }

    UFUNCTION(BlueprintPure, Category = "DrawingBoard|History")
    bool CanRedo() const { return History && History->CanRedo(); }

    UFUNCTION(BlueprintPure, Category = "DrawingBoard|History")
    FString GetUndoDescription() const { return History ? History->GetUndoDescription() : TEXT(""); }

    UFUNCTION(BlueprintPure, Category = "DrawingBoard|History")
    FString GetRedoDescription() const { return History ? History->GetRedoDescription() : TEXT(""); }

    UFUNCTION(BlueprintPure, Category = "DrawingBoard|History")
    int32 GetUndoSteps() const { return History ? History->GetUndoCount() : 0; }

    UFUNCTION(BlueprintPure, Category = "DrawingBoard|History")
    int32 GetRedoSteps() const { return History ? History->GetRedoCount() : 0; }

    UFUNCTION(BlueprintPure, Category = "DrawingBoard")
    bool IsDrawing() const { return bIsDrawing; }

protected:
    // ========================================================================
    // 输入处理
    // ========================================================================

    /** 鼠标按下开始绘制 */
    void OnMousePressed();

    /** 鼠标释放完成绘制 */
    void OnMouseReleased();

    /** Ctrl+Z 快捷键 */
    void OnUndoPressed();

    /** Ctrl+Y / Ctrl+Shift+Z 快捷键 */
    void OnRedoPressed();

private:
    // ========================================================================
    // 绘制状态
    // ========================================================================

    /** 是否正在绘制中 */
    bool bIsDrawing = false;

    /** 当前正在构建的笔画 */
    FBrushStroke CurrentStroke;

    /** 笔画ID生成器 */
    int32 NextStrokeId = 0;

    /** 绘制开始时间 */
    float DrawStartTime = 0.0f;

    // ========================================================================
    // 内部方法
    // ========================================================================

    /** 将屏幕坐标转换为画布UV坐标 */
    bool ScreenToCanvasUV(const FVector2D& ScreenPos, FVector2D& OutUV) const;

    /** 开始一次笔画 */
    void BeginStroke(const FVector2D& CanvasUV);

    /** 更新当前笔画（添加新点） */
    void UpdateStroke(const FVector2D& CanvasUV);

    /** 完成笔画，生成Command并提交到History */
    void EndStroke();

    /** 取消当前笔画（不生成Command） */
    void CancelStroke();

    /** 执行填充操作 */
    void PerformFill(const FVector2D& CanvasUV);
};
