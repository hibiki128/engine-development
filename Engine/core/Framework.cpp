#include "Framework.h"
#include "utility/debug/imgui/widget/ImGuiNotification.h"
#include "utility/scene/SceneRegistry.h"
#include "utility/scene/SceneSerializer.h"
#include <2d/bubble/BubbleManager.h>
#include <2d/ui/UIAnimator.h>
#include <Frame.h>
#include <attachment/AttachmentManager.h>
#include <camera/CameraManager.h>
#include <camera/debug/DebugCamera.h>
#include <debug/log/Logger.h>
#include <debug/profiler/CpuProfiler.h>
#include <debug/profiler/GpuProfiler.h>
#include <graphics/pipeline/ShaderHotReload.h>
#include <input/InputActions.h>
#include <iterator>
#include <light/LightGroup.h>
#include <light/ToonSettings.h>
#include <metaball/MetaBallGroupManager.h>
#include <object/Object3dInstancing.h>
#include <particle/gpu/ParticleCSSpawner.h>
#include <render/RenderCulling.h>
#include <render/SceneViewRenderer.h>
#include <render/target/RenderTextureManager.h>
#include <render/material/MaterialGraphManager.h>
#include <render/ToneMapSettings.h>
#include <render/bloom/BloomPass.h>
#include <render/raytracing/RaytracingScene.h>
#include <render/raytracing/RtAoPass.h>
#include <render/raytracing/RtShadowPass.h>
#include <render/ssao/SsaoRenderer.h>
#include <render/volumetric/VolumetricFogPass.h>
#include <shadow/ShadowMap.h>
#ifdef USE_IMGUI
#include <edit/undo/UndoRedoManager.h>
#include <scene/ScenePoseTracker.h>
#include <imgui.h>
#endif // USE_IMGUI

namespace Hagine {
void Framework::Run() {
    // ゲームの初期化
    Initialize();

    while (true) // ゲームループ
    {
        // 更新
        Update();
        // 終了リクエストが来たら抜ける
        if (IsEndRequest()) {
            break;
        }
        // 描画
        Draw();
    }
    // ゲームの終了
    Finalize();
}

void Framework::Initialize() {
    Logger::Info("Application initialization started.");

    // WindowsAPIの初期化
    winApp_ = std::make_unique<WinApp>();
    winApp_->Initialize();

    // DirectXCommonの初期化
    pDxCommon_ = DirectXCommon::GetInstance();
    pDxCommon_->Initialize(winApp_.get());

    // SRVマネージャの初期化
    pSrvManager_ = SrvManager::GetInstance();
    pSrvManager_->Initialize();

    // コリジョンマネージャの取得
    pCollisionManager_ = CollisionManager::GetInstance();

    // オブジェクトマネージャの取得
    pBaseObjectManager_ = BaseObjectManager::GetInstance();

    // スプライトマネージャの取得
    pSpriteManager_ = SpriteManager::GetInstance();

    // ImGuizmo の取得
#ifdef USE_IMGUI
    pImGuizmoManager_ = ImGuizmoManager::GetInstance();
#endif // USE_IMGUI

    // ImGui の初期化
#ifdef USE_IMGUI
    imGuiManager_ = std::make_unique<ImGuiManager>();
    imGuiManager_->Initialize(winApp_.get(), pImGuizmoManager_);
    imGuiManager_->GetIsShowMainUI() = true;
#endif // USE_IMGUI

    // offscreenのSRV作成
    pDxCommon_->CreateOffscreenSRV();
    // depthのSRV作成
    pDxCommon_->CreateDepthSRV();

    // 入力の初期化
    pInput_ = Input::GetInstance();
    pInput_->Init(winApp_->GetHInstance(), winApp_->GetHwnd());

    // パイプラインマネージャの初期化
    pPipeLineManager_ = PipelineManager::GetInstance();
    pPipeLineManager_->Initialize(pDxCommon_);

    // コンピュートパイプラインマネージャの初期化
    pComputePipelineManager_ = ComputePipelineManager::GetInstance();
    pComputePipelineManager_->Initialize(pDxCommon_);

    // コンピュートシェーダー版ポストエフェクトのパイプラインの初期化（PSO は初回使用時に生成）
    ComputeEffectPipeline::GetInstance()->Initialize(pDxCommon_);

    // シェーダーのホットリロードの初期化（パイプライン生成後）
    ShaderHotReload::GetInstance()->Initialize(pDxCommon_);

    // レイトレの加速構造と影パスの初期化（非対応環境では何もしない）
    RaytracingScene::GetInstance()->Initialize(pDxCommon_, pSrvManager_);
    RtShadowPass::GetInstance()->Initialize(pDxCommon_, pSrvManager_);

    // テクスチャマネージャの初期化
    pTextureManager_ = TextureManager::GetInstance();
    pTextureManager_->Initialize(pSrvManager_);

    // モデル共通部の初期化
    modelCommon_ = std::make_unique<ModelCommon>();
    modelCommon_->Initialize();

    // モデルマネージャの初期化
    pModelManager_ = ModelManager::GetInstance();
    pModelManager_->Initialize(pSrvManager_, modelCommon_.get());

    // プリミティブモデルの初期化
    pPrimitiveModel_ = PrimitiveModel::GetInstance();
    pPrimitiveModel_->Initialize();

    // スプライト共通部の初期化
    pSpriteCommon_ = SpriteCommon::GetInstance();
    pSpriteCommon_->Initialize();

    // パーティクル共通部の初期化
    pParticleCommon_ = ParticleCommon::GetInstance();
    pParticleCommon_->Initialize(pDxCommon_);

    // オーディオの初期化
    pAudio_ = Audio::GetInstance();
    pAudio_->Initialize();

    // 画面撮影とデバッグコンソールの初期化
    CaptureManager::GetInstance()->Initialize(pDxCommon_);
    DebugConsole::GetInstance()->Initialize();

    // 演出タイムラインの初期化
    TimelineManager::GetInstance()->Initialize();

    // 音楽エンジンの初期化（Audio の後）
    MusicEngine::GetInstance()->Initialize(pAudio_->GetXAudio2());

    // シーン遷移の生成
    sceneTransition_ = std::make_unique<SceneTransition>();

    // シーンマネージャの初期化
    pSceneManager_ = SceneManager::GetInstance();
    pSceneManager_->Initialize(sceneTransition_.get());
    pSceneManager_->SetWinApp(winApp_.get());

    // オフスクリーンの初期化
    offscreen_ = std::make_unique<OffScreen>();
    offscreen_->Initialize();
    pSceneManager_->SetOffScreen(offscreen_.get());

    // 描画システムの初期化
    pDrawSystem_ = std::make_unique<DrawSystem>();
    pDrawSystem_->Initialize(pDxCommon_, pSrvManager_, offscreen_.get(), pSceneManager_, pCollisionManager_);
    pSceneManager_->SetDrawSystem(pDrawSystem_.get());
#ifdef USE_IMGUI
    imGuiManager_->SetDrawSystem(pDrawSystem_.get());
#endif // USE_IMGUI

    // 線描画の初期化
    pLineRenderer_ = LineRenderer::GetInstance();
    pLineRenderer_->Initialize();

    // スカイボックスの取得
    pSkyBox_ = SkyBox::GetInstance();

    // ライトの初期化
    pLightGroup_ = LightGroup::GetInstance();
    pLightGroup_->Initialize();
    // トゥーンシェーディングの設定
    ToonSettings::GetInstance()->Initialize();
    ToonSettings::GetInstance()->LoadData("ToonData");
    // 露出・トーンマップの設定
    ToneMapSettings::GetInstance()->Initialize();

    // ディファードレンダラーの初期化（SrvManager・PipelineManager・LightGroup の後）
    pDeferredRenderer_ = DeferredRenderer::GetInstance();
    pDeferredRenderer_->Initialize();
    // SSAO の初期化（ディファードの後）
    SsaoRenderer::GetInstance()->Initialize();
    // RT の遮蔽の初期化
    RtAoPass::GetInstance()->Initialize(pDxCommon_, pSrvManager_);
    // ブルームの初期化
    BloomPass::GetInstance()->Initialize();
    // ボリュメトリックフォグの初期化
    VolumetricFogPass::GetInstance()->Initialize();

    // パーティクルエディタの初期化
    pParticleEditor_ = ParticleEditor::GetInstance();
    pParticleEditor_->Initialize();

    // パーティクルグループマネージャの初期化
    pParticleGroupManager_ = ParticleGroupManager::GetInstance();
    pParticleGroupManager_->Initialize();

    // GPU パーティクルエディタの初期化
    pParticleCSEditor_ = ParticleCSEditor::GetInstance();
    pParticleCSEditor_->Initialize();

    // GPU パーティクルグループマネージャの初期化
    pParticleCSGroupManager_ = ParticleCSGroupManager::GetInstance();
    pParticleCSGroupManager_->Initialize();

    // GPU パーティクルフィールドマネージャの初期化
    pParticleCSFieldManager_ = ParticleCSFieldManager::GetInstance();
    pParticleCSFieldManager_->Initialize();

    // ショートカットの初期化
    shortcutManager_ = std::make_unique<ShortcutManager>();
    shortcutManager_->Initialize(pInput_);

    // モーションエディタの取得
    pMotionEditor_ = MotionEditor::GetInstance();

    // CSV 読み込みの生成
    csvLoad_ = std::make_unique<CsvLoad>();

    // シャドウマップの初期化
    ShadowMap::GetInstance()->Initialize();
    ShadowMap::GetInstance()->LoadConfig();

    // 時間の初期化
    Frame::Init();

    Logger::Info("Application initialization finished.");
}

void Framework::Finalize() {
    Logger::Info("Application shutting down.");

    pCollisionManager_->Clear();
    pSceneManager_->Finalize();
    sceneTransition_->Finalize();
    winApp_->Finalize();
    // シェーダー監視スレッドの終了（パイプラインより先）
    ShaderHotReload::GetInstance()->Finalize();
    pPipeLineManager_->Finalize();
    pComputePipelineManager_->Finalize();
    ComputeEffectPipeline::GetInstance()->Finalize();
    // 描画テクスチャ・マテリアルグラフ（TextureManager より先）
    RenderTextureManager::GetInstance()->Finalize();
    MaterialGraphManager::GetInstance()->Finalize();
    pTextureManager_->Finalize();
    // メタボールのモデルを返却（ModelManager より先）
    MetaBallGroupManager::GetInstance()->Finalize();
    pModelManager_->Finalize();
    pPrimitiveModel_->Finalize();
    pParticleGroupManager_->Finalize();
    // 実行時配置のエミッターを破棄（グループマネージャーより先）
    ParticleCSSpawner::GetInstance()->Finalize();
    pParticleCSGroupManager_->Finalize();
    csvLoad_->Finalize();

#ifdef USE_IMGUI
    imGuiManager_->Finalize();
    pImGuizmoManager_->Finalize();
#endif
    shortcutManager_->Finalize();
    pSpriteManager_->Finalize();
    pLineRenderer_->Finalize();
    SsaoRenderer::GetInstance()->Finalize();
    BloomPass::GetInstance()->Finalize();
    VolumetricFogPass::GetInstance()->Finalize();
    // 加速構造の解放（SRVマネージャーより先）
    RtAoPass::GetInstance()->Finalize();
    RtShadowPass::GetInstance()->Finalize();
    RaytracingScene::GetInstance()->Finalize();
    pDeferredRenderer_->Finalize();
    pSkyBox_->Finalize();
    SceneViewRenderer::GetInstance()->Finalize();
    ShadowMap::GetInstance()->Finalize();
    pSrvManager_->Finalize();
    // 書き出し待ちの画像を出力してスレッドを終了
    CaptureManager::GetInstance()->Finalize();
    DebugConsole::GetInstance()->Finalize();
    TimelineManager::GetInstance()->Finalize();
    // ミキサースレッドとソースボイスの解放（XAudio2 より先）
    MusicEngine::GetInstance()->Finalize();
    pAudio_->Finalize();
    pLightGroup_->Finalize();
    ToonSettings::GetInstance()->Finalize();
    ToneMapSettings::GetInstance()->Finalize();
    AttachmentManager::GetInstance()->Finalize();
    pMotionEditor_->Finalize();
    pParticleEditor_->Finalize();
    pParticleCSFieldManager_->Finalize();
    pParticleCSEditor_->Finalize();
    pSpriteCommon_->Finalize();
    pParticleCommon_->Finalize();
    modelCommon_->Finalize();

    pBaseObjectManager_->Finalize();
    CameraManager::GetInstance()->Finalize();      // カメラが持つ定数バッファの解放
    Object3dInstancing::GetInstance()->Finalize(); // インスタンシング用アップロードバッファの解放
    GpuProfiler::GetInstance()->Finalize();        // クエリヒープと読み戻しバッファの解放
    pDxCommon_->Finalize();
}

void Framework::RegisterShortcutKey() {
    // フルスクリーン
    shortcutManager_->RegisterShortcut("FullScreen", DIK_F11, [this]() {
        winApp_->ToggleFullScreen();
    });
    // スクリーンショット
    shortcutManager_->RegisterShortcut("Screenshot", DIK_F9, []() {
        CaptureManager::GetInstance()->RequestScreenshot();
    });
    // 連番録画の開始・停止
    shortcutManager_->RegisterShortcut("RecordToggle", DIK_F10, []() {
        CaptureManager *capture = CaptureManager::GetInstance();
        if (capture->IsRecording()) {
            capture->StopSequence();
        } else {
            capture->StartSequence();
        }
    });
#ifdef USE_IMGUI
    shortcutManager_->RegisterShortcut("ShowShortcuts", DIK_F1, [this]() {
        imGuiManager_->SetShortcutWindow(true);
    });
    // 再生 / 一時停止のトグル（Unity の Ctrl+P 相当）
    shortcutManager_->RegisterShortcut("PlayPause", {DIK_LCONTROL, DIK_P}, []() {
        PlayModeManager *playMode = PlayModeManager::GetInstance();
        if (playMode->IsPlaying()) {
            playMode->Pause();
        } else {
            playMode->Play();
        }
    });
    // 停止（再生前の状態へ戻す）
    shortcutManager_->RegisterShortcut("PlayStop", {DIK_LCONTROL, DIK_LSHIFT, DIK_P}, []() {
        PlayModeManager::GetInstance()->RequestStop();
    });
    // デバッグカメラ切り替え
    shortcutManager_->RegisterShortcut("DebugCamera", DIK_F3, [this]() {
        BaseScene *currentScene = pSceneManager_->GetBaseScene();
        if (!currentScene) {
            return;
        }
        const bool active = currentScene->ToggleDebugCamera();
        ImGuiNotification::Post(active ? "デバッグカメラ: ON (WASD/Space/Shift・右ドラッグで回転)"
                                       : "デバッグカメラ: OFF",
                                active ? Vector4{0.45f, 0.68f, 0.52f, 1.0f}
                                       : Vector4{0.55f, 0.55f, 0.60f, 1.0f});
    });
    // オブジェクトロード
    shortcutManager_->RegisterShortcut("ObjectLoad", {DIK_LSHIFT, DIK_LCONTROL, DIK_M}, [this]() {
        pBaseObjectManager_->OpenObjectLoadModal();
    });
    // 終了
    shortcutManager_->RegisterShortcut("End", {DIK_LALT, DIK_F4}, [this]() {
        winApp_->ClosedWindow();
    });
    // シーンを上書き保存（確認を出す）
    shortcutManager_->RegisterShortcut("SceneSave", {DIK_LCONTROL, DIK_LSHIFT, DIK_S}, []() {
        SceneSerializer::GetInstance()->RequestSaveCurrentScene();
    });
    // 名前を付けて保存（保存する物も確認）
    shortcutManager_->RegisterShortcut("SceneSaveAs", {DIK_LCONTROL, DIK_LSHIFT, DIK_F}, []() {
        SceneSerializer::GetInstance()->OpenSaveDialog();
    });
    // シーン読み込み
    shortcutManager_->RegisterShortcut("SceneLoad", {DIK_LCONTROL, DIK_LSHIFT, DIK_L}, []() {
        SceneSerializer::GetInstance()->OpenLoadDialog();
    });
    // モデル作成
    shortcutManager_->RegisterShortcut("CreateModel", {DIK_LCONTROL, DIK_LSHIFT, DIK_N}, [this]() {
        pBaseObjectManager_->OpenObjectCreationModal();
    });
    // シーン切替（SceneRegistry に自己登録された全シーンへ Ctrl+数字 を割り当てる）
    const std::vector<std::string> sceneNames = SceneRegistry::GetInstance()->GetSceneNames();
    constexpr BYTE kNumberKeys[] = {DIK_1, DIK_2, DIK_3, DIK_4, DIK_5, DIK_6, DIK_7, DIK_8, DIK_9};
    for (size_t i = 0; i < sceneNames.size() && i < std::size(kNumberKeys); ++i) {
        const std::string sceneName = sceneNames[i];
        shortcutManager_->RegisterShortcut(sceneName + "Scene", {DIK_LCONTROL, kNumberKeys[i]}, [this, sceneName]() {
            pSceneManager_->SceneSelection(sceneName);
        });
    }
    // ゲームデバッグ画面切り替え
    shortcutManager_->RegisterShortcut("SwitchMode", DIK_F5, [this]() {
        imGuiManager_->GetIsShowMainUI() = !imGuiManager_->GetIsShowMainUI();
    });
    // 元に戻す（ImGuiのテキスト入力中は入力欄自身のUndoを優先してスキップ）
    shortcutManager_->RegisterShortcut("Undo", {DIK_LCONTROL, DIK_Z}, []() {
        if (ImGui::GetCurrentContext() && ImGui::GetIO().WantTextInput) {
            return;
        }
        UndoRedoManager *undoMgr = UndoRedoManager::GetInstance();
        const std::string label = undoMgr->GetUndoLabel();
        if (undoMgr->Undo()) {
            ImGuiNotification::Post("元に戻す: " + label, {0.42f, 0.66f, 0.68f, 1.0f});
        }
    });
    // やり直し
    shortcutManager_->RegisterShortcut("Redo", {DIK_LCONTROL, DIK_Y}, []() {
        if (ImGui::GetCurrentContext() && ImGui::GetIO().WantTextInput) {
            return;
        }
        UndoRedoManager *undoMgr = UndoRedoManager::GetInstance();
        const std::string label = undoMgr->GetRedoLabel();
        if (undoMgr->Redo()) {
            ImGuiNotification::Post("やり直し: " + label, {0.42f, 0.66f, 0.68f, 1.0f});
        }
    });
    // コピー
    shortcutManager_->RegisterShortcut("Copy", {DIK_LCONTROL, DIK_C}, [this]() {
        pImGuizmoManager_->CopySelectedObjects();
    });
    // ペースト
    shortcutManager_->RegisterShortcut("Paste", {DIK_LCONTROL, DIK_V}, [this]() {
        pImGuizmoManager_->PasteObjects();
    });
    // 複製（コピーバッファを経由しない）
    shortcutManager_->RegisterShortcut("Duplicate", {DIK_LCONTROL, DIK_G}, [this]() {
        pImGuizmoManager_->DuplicateSelectedObjects();
    });
    // デリート
    shortcutManager_->RegisterShortcut("Delete", DIK_DELETE, [this]() {
        pImGuizmoManager_->DeleteSelectedObjects();
    });

#endif // USE_IMGUI
}

void Framework::Update() {

    // deltaTime の更新
    Frame::Update();

    // 保存された HLSL のパイプラインを作り直し
    ShaderHotReload::GetInstance()->Update();

    // GPU が使い終わったモデルと SRV 番号を破棄
    pModelManager_->Update();
    pSrvManager_->Update();
    // GPU パーティクルの再利用プールのうち長く使われていない分を解放
    pParticleCSGroupManager_->PruneIdlePool();

    // 線の積み上げをリセットし、視錐台カリングの平面を更新（前フレームのカメラ行列）
    if (BaseScene *currentScene = pSceneManager_->GetBaseScene()) {
        pLineRenderer_->BeginFrame(*currentScene->GetViewProjection());

        // デバッグカメラ使用中はメインカメラの行列でカリング
        DebugCamera *pDebugCamera = currentScene->GetDebugCamera();
        Camera *pMainCamera = pDebugCamera ? pDebugCamera->GetPreviousCamera() : nullptr;
        if (pMainCamera) {
            const ViewProjection &mainView = pMainCamera->GetViewProjection();
            const Matrix4x4 mainViewProjection = mainView.matView_ * mainView.matProjection_;
            RenderCulling::SetInspectionCamera(&mainViewProjection);
        } else {
            RenderCulling::SetInspectionCamera(nullptr);
        }
        RenderCulling::SubmitDebugLines();
    }

    // 動的ポイントライトの登録をリセット（反映は DrawSystem）
    pLightGroup_->ClearDynamicPointLights();

    // ゲーム世界を更新するか（描画・エディタ・カメラ・トランスフォームは止めない）
#ifdef USE_IMGUI
    const bool updateGameWorld = PlayModeManager::GetInstance()->ShouldUpdateGame();
#else
    const bool updateGameWorld = true;
#endif // USE_IMGUI

#ifdef USE_IMGUI
    // エディタで動かした物を記録
    ScenePoseTracker::GetInstance()->DetectEditorEdits(pBaseObjectManager_->GetObjects());
#endif // USE_IMGUI

    if (updateGameWorld) {
        HAGINE_CPU_PROFILE("Update/ParticleField");
        pParticleCSFieldManager_->Update();
    }
    {
        HAGINE_CPU_PROFILE("Update/Scene(logic+ImGui)");
        pSceneManager_->Update();
    }
    {
        // 演出タイムライン（BaseObjectManager::Update より前、一時停止中も更新）
        HAGINE_CPU_PROFILE("Update/Timeline");
        TimelineManager::GetInstance()->Update(Frame::DeltaTime());
    }
    {
        HAGINE_CPU_PROFILE("Update/Objects(anim+phys)");
        pBaseObjectManager_->Update();
    }
    {
        // 吹き出しの出方・文字送り（UI より先）
        BubbleManager::GetInstance()->Update(Frame::UnscaledDeltaTime());
    }
    {
        // UIトゥイーンの補間とグループ相対位置の反映（実時間、スプライト行列構築の前）
        HAGINE_CPU_PROFILE("Update/UIAnimator");
        UIAnimator::GetInstance()->Update(Frame::UnscaledDeltaTime());
    }
    {
        HAGINE_CPU_PROFILE("Update/Sprites");
        pSpriteManager_->UpdateAll(Frame::UnscaledDeltaTime());
    }
    {
        // 差し替えで退避したテクスチャリソースを解放
        pTextureManager_->EndFrame();
    }
#ifdef USE_IMGUI
    // コライダー窓・インスペクタから頼まれた削除を実行
    pCollisionManager_->ProcessEditorRequests();
#endif // USE_IMGUI
    {
        // 停止中は位置と当たっている表示のみ更新
        HAGINE_CPU_PROFILE("Update/Collision");
        if (updateGameWorld) {
            pCollisionManager_->Update();
        } else {
            pCollisionManager_->UpdateWhileStopped();
        }
    }
    {
        // 種類をまたいだ親子付けを解決（ワールド行列確定後、ライト更新より前）
        HAGINE_CPU_PROFILE("Update/Attachment");
        AttachmentManager::GetInstance()->Update();
        // 親子付けで動いたカメラを描画用の出力へ反映
        CameraManager::GetInstance()->SyncOutput();
    }
#ifdef USE_IMGUI
    // ゲームの更新を終えた姿勢を記録
    ScenePoseTracker::GetInstance()->RecordFramePoses(pBaseObjectManager_->GetObjects());
#endif // USE_IMGUI
    {
        HAGINE_CPU_PROFILE("Update/Light");
        LightGroup::GetInstance()->Update(*pSceneManager_->GetBaseScene()->GetViewProjection());
        ToonSettings::GetInstance()->Update();
    }
    {
        // 3Dオーディオの聞き手をカメラに合わせ、フェード進行と再生済みボイスを回収
        HAGINE_CPU_PROFILE("Update/Audio");
        // 音は実時間で進める
        const float deltaTime = Frame::UnscaledDeltaTime();
        if (BaseScene *currentScene = pSceneManager_->GetBaseScene()) {
            const ViewProjection &viewProjection = *currentScene->GetViewProjection();
            SoundListener listener;
            listener.position = viewProjection.translation_;
            // カメラのワールド行列の基底から右方向と前方向を取得
            listener.right = Vector3(viewProjection.matWorld_.m[0][0], viewProjection.matWorld_.m[0][1],
                                     viewProjection.matWorld_.m[0][2])
                                 .Normalize();
            listener.forward = Vector3(viewProjection.matWorld_.m[2][0], viewProjection.matWorld_.m[2][1],
                                       viewProjection.matWorld_.m[2][2])
                                   .Normalize();
            // ドップラー用の速度を前フレームとの差から算出（シーン切り替え直後は 0）
            if (audioListenerInitialized_ && deltaTime > 0.0f) {
                listener.velocity = (listener.position - audioListenerPreviousPosition_) * (1.0f / deltaTime);
            }
            audioListenerPreviousPosition_ = listener.position;
            audioListenerInitialized_ = true;
            pAudio_->SetListener(listener);
        }
        pAudio_->Update(deltaTime);
    }

    {
        HAGINE_CPU_PROFILE("Update/Input");
        pInput_->Update();
        // 行動の名前で引く入力（キーコンフィグ）を更新
        InputActions::GetInstance()->Update();
        shortcutManager_->Update();
        endRequest_ = winApp_->ProcessMessage();
    }

#ifdef USE_IMGUI
    // コマ送りの1フレームを消費
    PlayModeManager::GetInstance()->EndFrame();
#endif // USE_IMGUI

    // ウィンドウサイズの変更にスワップチェーンを追従
    {
        uint32_t newWidth = 0, newHeight = 0;
        if (winApp_->ConsumeResize(newWidth, newHeight)) {
            pDxCommon_->ResizeSwapChain(newWidth, newHeight);
        }
    }
}

void Framework::LoadResource() {

    pTextureManager_->LoadAllTextures();

    // フォントの読み込み（画面に出す最大の文字より大きいサイズ）
    pTextureManager_->LoadFontTexture("NotoSansJP-Medium.ttf", 256);
    pTextureManager_->LoadFontTexture("Buildingsandundertherailwaytracksfree_ver.otf", 256);

    ImGuiNotification::Post("全ての基本リソースを読み込みました", {0.2f, 0.8f, 0.2f, 1.0f});
    Logger::Info("All base resources loaded.");
}

void Framework::PlaySounds() {
}

void Framework::Draw() {
}
} // namespace Hagine
