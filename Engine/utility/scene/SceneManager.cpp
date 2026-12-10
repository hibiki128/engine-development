#include "SceneManager.h"
#include <particle/gpu/ParticleCSGroupManager.h>
#include <object/base/BaseObjectManager.h>
#include <object/base/BaseObject.h>
#include <camera/debug/DebugCamera.h>
#include <render/DrawSystem.h>
#include <OffScreen.h>
#include "SceneTransition.h"
#include "SceneSerializer.h"
#include <DirectXCommon.h>
#include <SpriteManager.h>
#include <2d/bubble/BubbleManager.h>
#include <2d/ui/UIAnimator.h>
#include <camera/CameraManager.h>
#include <event/EventManager.h>
#include <object/group/ObjectGroupManager.h>
#include <cassert>
#include <particle/gpu/ParticleCSSpawner.h>
#include <render/target/RenderTextureManager.h>
#include <utility/debug/imgui/widget/ImGuiNotification.h>
#ifdef USE_IMGUI
#include <chrono>
#include <edit/undo/UndoRedoManager.h>
#include <edit/play/PlayModeManager.h>
#include <utility/debug/imgui/widget/ConfirmDialog.h>
#include "ScenePoseTracker.h"
#endif // USE_IMGUI

namespace Hagine {
SceneManager::~SceneManager() {
}

void SceneManager::Initialize(SceneTransition *transition) {
    pTransition_ = transition;
    pTransition_->Initialize();
}

void SceneManager::SceneFinalize() {
    if (scene_) {
        scene_->Finalize();
        firstChange_ = false;
    }
}

void SceneManager::Finalize() {
    // 次シーンが残っていれば先に解放
    nextScene_.reset();
    // 現在のシーンを解放
    scene_.reset();
    // イベントの範囲を破棄
    EventManager::GetInstance()->Clear();
}

void SceneManager::Update() {
    bool isSceneReplaced = false; // このフレームでシーンを作り直したか

#ifdef USE_IMGUI
    // 予約されたシーンの作り直し（フレーム先頭で実行）
    if (rebuildRequested_) {
        rebuildRequested_ = false;
        // シーン切り替えの予約を優先
        if (nextScene_) {
            onSceneRebuilt_ = nullptr;
        } else {
            RebuildCurrentScene();
            isSceneReplaced = true;
        }
    }
#endif // USE_IMGUI

    // 次のシーンへの切り替え
    if (nextScene_) {
        if (!firstChange_) {
            pTransition_->SetFadeInFinish(true);
            firstChange_ = true;
        }
        SceneChange();
        isSceneReplaced = true;
    }

    if (!pTransition_->IsEnd()) {
        transitionEnd_ = false;
        pTransition_->Update();
    } else {
        transitionEnd_ = true;
    }

    if (scene_) {
#ifdef USE_IMGUI
        const bool shouldUpdateGame = PlayModeManager::GetInstance()->ShouldUpdateGame();
#else
        const bool shouldUpdateGame = true;
#endif // USE_IMGUI

        // イベントの判定（シーンが変わったフレームは省略）
        if (shouldUpdateGame && !isSceneReplaced) {
            EventManager::GetInstance()->Update();
        }

        // 一時停止・停止中はゲームロジックを停止
        if (shouldUpdateGame) {
            scene_->Update();
        } else {
            // 停止中もデバッグカメラは更新
            scene_->UpdateDebugCamera();
        }

        // 全カメラの更新と描画用出力の作り直し
        CameraManager::GetInstance()->Update();

        // イベントの範囲の線
        EventManager::GetInstance()->DebugDraw(*scene_->GetViewProjection());
    }
}

void SceneManager::Draw() {
    if (scene_) {
        scene_->Draw();
    }
}

void SceneManager::DrawForOffScreen() {
    if (scene_) {
        scene_->DrawForOffScreen();
    }
}

void SceneManager::SceneSelection(const std::string &sceneName, const std::string &transitionPreset) {
#ifdef USE_IMGUI
    if (!pTransition_->IsEnd() && pTransition_->FadeInStart()) {
        return;
    }
    std::unique_ptr<BaseScene> selected = SceneRegistry::GetInstance()->Create(sceneName);
    if (!selected) {
        return; // 未登録のシーン名
    }
    pTransition_->Reset();
    pTransition_->Prepare(currentSceneName_, sceneName, transitionPreset);
    nextScene_ = std::move(selected);
    // 各種参照の注入
    nextScene_->SetOffScreen(pOffscreen_);
    nextScene_->SetDrawSystem(pDrawSystem_);
    nextScene_->SetWinApp(pWinApp_);
    // 現在のシーン名を更新
    currentSceneName_ = sceneName;
    pTransition_->SetFadeInStart(true);
#endif // USE_IMGUI
}

void SceneManager::DrawTransition(ID3D12Resource *pTarget) {
    // 遷移の描画
    pTransition_->Draw(pTarget);
}

void SceneManager::SceneChange(const std::string &sceneName, const std::string &transitionPreset) {
    if (!pTransition_->IsEnd() && pTransition_->FadeInStart()) {
        return; // 遷移中
    }
    pTransition_->Reset();
    // 遷移演出の準備（シーン名の更新前に実行）
    pTransition_->Prepare(scene_ ? currentSceneName_ : std::string(), sceneName, transitionPreset);
    assert(nextScene_ == nullptr);

    currentSceneName_ = sceneName;

    // 次シーンを生成（REGISTER_SCENE で登録済みのシーン）
    nextScene_ = SceneRegistry::GetInstance()->Create(sceneName);
    assert(nextScene_ && "シーンが登録されていません。REGISTER_SCENE を確認してください");
    nextScene_->SetOffScreen(pOffscreen_);
    nextScene_->SetDrawSystem(pDrawSystem_);
    nextScene_->SetWinApp(pWinApp_);
    if (!firstChange_) {
        pTransition_->SetFadeOutStart(true);
    } else {
        pTransition_->SetFadeInStart(true);
    }
}

void SceneManager::SceneChange() {
    if (pTransition_->FadeInFinish()) {
        // 旧シーンの終了
        if (scene_) {
            // GPU の作業完了を待機
            DirectXCommon::GetInstance()->WaitForGPU();

            scene_->Finalize();
            // 旧シーンを解放
            scene_.reset();
            // 実行時配置の GPU パーティクルを破棄（オブジェクトとグループの破棄より前に実行）
            ParticleCSSpawner::GetInstance()->ClearSceneScoped();
            BaseObjectManager::GetInstance()->RemoveAllObjects();
            SpriteManager::GetInstance()->Clear();
            BubbleManager::GetInstance()->Clear();
            RenderTextureManager::GetInstance()->Clear();
            // 旧シーンのカメラを破棄
            CameraManager::GetInstance()->Clear();
            ObjectGroupManager::GetInstance()->Clear();
            EventManager::GetInstance()->Clear();
#ifndef USE_IMGUI
            ParticleCSGroupManager::GetInstance()->ClearIndependentGroups();
#endif // USE_IMGUI
#ifdef USE_IMGUI
            // 編集履歴を破棄
            UndoRedoManager::GetInstance()->Clear();
            // 再生モードのスナップショットを破棄
            PlayModeManager::GetInstance()->OnSceneChanged();
            // 姿勢の記録と確認ダイアログを破棄
            ScenePoseTracker::GetInstance()->Clear();
            ConfirmDialog::Close();
#endif // USE_IMGUI
        }

        // 旧シーンの描画エントリを全削除
        if (pDrawSystem_) {
            pDrawSystem_->Clear();
        }

        // 次シーンへ切り替え
        scene_ = std::move(nextScene_);

        // UI アニメーションの読み込み
        UIAnimator::GetInstance()->Load();

        scene_->SetSceneManager(this);
        InitializeSceneWithSavedLayout();
        pTransition_->SetFadeOutStart(true);
        ImGuiNotification::Post("シーンを切り替えました: " + currentSceneName_, {0.4f, 0.8f, 1.0f, 1.0f});
    }
}

void SceneManager::InitializeSceneWithSavedLayout() {
    // 保存済みの配置を読み込み（Initialize から名前で取得できるよう先に実行）
    SceneSerializer::GetInstance()->LoadIfExists(currentSceneName_);

    // スプライトを読み込み（保存先はシーン名のフォルダ）
    {
        ImGuiNotification::ScopedMute mute;
        SpriteManager::GetInstance()->LoadFolder(currentSceneName_);
    }

    // 開始時の吹き出しと UI グループの表示（Initialize より先に実行）
    BubbleManager::GetInstance()->ShowSceneStartBubbles(currentSceneName_);
    UIAnimator::GetInstance()->ResetForSceneStart();

    scene_->Initialize();

    // ゲーム側のオブジェクトの子として保存された物を付け直し
    BaseObjectManager::GetInstance()->ResolvePendingParents();
}

#ifdef USE_IMGUI
bool SceneManager::RequestSceneRebuild(std::function<void()> onRebuilt) {
    if (!scene_ || currentSceneName_.empty()) {
        return false;
    }
    // 作り直せないシーン名
    if (!SceneRegistry::GetInstance()->Contains(currentSceneName_)) {
        return false;
    }
    rebuildRequested_ = true;
    onSceneRebuilt_ = std::move(onRebuilt);
    return true;
}

void SceneManager::RebuildCurrentScene() {
    // 作り直し中の通知を抑制
    ImGuiNotification::ScopedMute mute;

    // 所要時間の計測開始
    const auto rebuildStart = std::chrono::steady_clock::now();

    // 新しいシーンを先に生成
    std::unique_ptr<BaseScene> rebuilt = SceneRegistry::GetInstance()->Create(currentSceneName_);
    if (!rebuilt) {
        onSceneRebuilt_ = nullptr;
        return;
    }

    // デバッグカメラの視点を控える
    bool debugCameraActive = false;
    Vector3 debugCameraRotation{};
    Vector3 debugCameraTranslation{};
    if (DebugCamera *debugCamera = scene_->GetDebugCamera()) {
        debugCameraActive = debugCamera->GetActive();
        debugCameraRotation = debugCamera->rotation_;
        debugCameraTranslation = debugCamera->translation_;
    }

    // ---- 旧シーンの破棄（順序は SceneChange と同じ）----
    // GPU の作業完了を待機
    DirectXCommon::GetInstance()->WaitForGPU();
    scene_->Finalize();
    scene_.reset();
    // 実行時配置の GPU パーティクルを破棄（オブジェクト破棄より前に実行）
    ParticleCSSpawner::GetInstance()->ClearSceneScoped();
    BaseObjectManager::GetInstance()->RemoveAllObjects();
    SpriteManager::GetInstance()->Clear();
    BubbleManager::GetInstance()->Clear();
    RenderTextureManager::GetInstance()->Clear();
    CameraManager::GetInstance()->Clear();
    ObjectGroupManager::GetInstance()->Clear();
    EventManager::GetInstance()->Clear();
    // 旧シーンの描画エントリを全削除
    if (pDrawSystem_) {
        pDrawSystem_->Clear();
    }
    // 姿勢の記録を破棄（Undo 履歴は維持）
    ScenePoseTracker::GetInstance()->Clear();

    // ---- 同じシーンを作り直す ----
    scene_ = std::move(rebuilt);
    scene_->SetOffScreen(pOffscreen_);
    scene_->SetDrawSystem(pDrawSystem_);
    scene_->SetWinApp(pWinApp_);
    scene_->SetSceneManager(this);
    InitializeSceneWithSavedLayout();

    // 控えた視点を新しいデバッグカメラへ反映
    if (DebugCamera *debugCamera = scene_->GetDebugCamera()) {
        debugCamera->rotation_ = debugCameraRotation;
        debugCamera->translation_ = debugCameraTranslation;
        debugCamera->SetActive(debugCameraActive);
    }

    // ---- 未保存の編集を適用 ----
    if (onSceneRebuilt_) {
        std::function<void()> callback = std::move(onSceneRebuilt_);
        onSceneRebuilt_ = nullptr;
        callback();
    }

    const std::chrono::duration<float, std::milli> elapsed = std::chrono::steady_clock::now() - rebuildStart;
    lastRebuildMilliseconds_ = elapsed.count();
    hasRebuildMeasurement_ = true;
}
#endif // USE_IMGUI
} // namespace Hagine
