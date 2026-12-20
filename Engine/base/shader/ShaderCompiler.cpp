#include "ShaderCompiler.h"
#include "cassert"
#include "format"
#include <asset/AssetCache.h>
#include <asset/AssetReport.h>
#include <debug/log/Logger.h>
#include <string/StringUtility.h>

namespace Hagine {
using namespace Logger;
using namespace StringUtility;

namespace {

constexpr uint32_t kShaderKind = 0x52444853; // "SHDR"
constexpr uint64_t kShaderVersion = 1;       // 保存形式の版

// 最適化の指定（Debug はシェーダーデバッガ用に最適化なし）
#ifdef _DEBUG
constexpr const wchar_t *kOptimizeOption = L"-Od";
#else
constexpr const wchar_t *kOptimizeOption = L"-O3";
#endif

/// <summary>
/// 読み込んだ include ファイルを記録する include ハンドラ
/// </summary>
class IncludeRecorder final : public IDxcIncludeHandler
{
  public:
    /// <summary>
    /// コンストラクタ
    /// </summary>
    /// <param name="inner">実際に読み込む include ハンドラ</param>
    explicit IncludeRecorder(IDxcIncludeHandler *inner) : inner_(inner) {}

    /// <summary>
    /// include ファイルを読み込んでパスを記録
    /// </summary>
    HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR pFilename, IDxcBlob **ppIncludeSource) override
    {
        const HRESULT hr = inner_->LoadSource(pFilename, ppIncludeSource);
        if (SUCCEEDED(hr) && pFilename)
        {
            paths_.push_back(ConvertString(std::wstring(pFilename)));
        }
        return hr;
    }

    /// <summary>
    /// インターフェイスの取得
    /// </summary>
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppvObject) override
    {
        if (!ppvObject)
        {
            return E_POINTER;
        }
        if (riid == __uuidof(IDxcIncludeHandler) || riid == __uuidof(IUnknown))
        {
            *ppvObject = static_cast<IDxcIncludeHandler *>(this);
            return S_OK;
        }
        *ppvObject = nullptr;
        return E_NOINTERFACE;
    }

    /// <summary>
    /// 参照の追加（寿命は呼び出し側で管理）
    /// </summary>
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }

    /// <summary>
    /// 参照の解放（寿命は呼び出し側で管理）
    /// </summary>
    ULONG STDMETHODCALLTYPE Release() override { return 1; }

    /// <summary>
    /// 記録したパスを取得
    /// </summary>
    const std::vector<std::string> &GetPaths() const { return paths_; }

  private:
    IDxcIncludeHandler *inner_ = nullptr; // 実際に読み込む include ハンドラ
    std::vector<std::string> paths_;      // 読み込んだ include ファイル
};

} // namespace

void ShaderCompiler::Initialize()
{
    HRESULT hr;

    // DXC コンパイラを初期化
    hr = DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&pDxcUtils_));
    assert(SUCCEEDED(hr));
    hr = DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&pDxcCompiler_));
    assert(SUCCEEDED(hr));

    // include ハンドラを作成
    hr = pDxcUtils_->CreateDefaultIncludeHandler(&pIncludeHandler_);
    assert(SUCCEEDED(hr));
}

void ShaderCompiler::Finalize()
{
    // DXC の解放前にコンパイル結果を破棄
    cache_.clear();

    // DXC 関連を解放
    if (pIncludeHandler_)
    {
        pIncludeHandler_->Release();
        pIncludeHandler_ = nullptr;
    }
    if (pDxcCompiler_)
    {
        pDxcCompiler_->Release();
        pDxcCompiler_ = nullptr;
    }
    if (pDxcUtils_)
    {
        pDxcUtils_->Release();
        pDxcUtils_ = nullptr;
    }
}

IDxcBlob *ShaderCompiler::Compile(const std::wstring &filePath, const wchar_t *profile)
{
    return CompileWithReflection(filePath, profile, nullptr);
}

IDxcBlob *ShaderCompiler::CompileWithReflection(const std::wstring &filePath, const wchar_t *profile,
                                                ID3D12ShaderReflection **ppReflection)
{
    if (ppReflection)
    {
        *ppReflection = nullptr;
    }

    // 更新されていないファイルはメモリ上の結果を使用（参照を1つ足して返却）
    const std::wstring cacheKey = filePath + L"|" + profile;
    std::error_code timeError;
    const std::filesystem::file_time_type writeTime = std::filesystem::last_write_time(filePath, timeError);
    if (!timeError)
    {
        auto cached = cache_.find(cacheKey);
        if (cached != cache_.end() && cached->second.writeTime == writeTime && cached->second.object)
        {
            ++cacheHits_;
            if (ppReflection)
            {
                CreateReflectionFromCache(cached->second, ppReflection);
            }
            IDxcBlob *pBlob = cached->second.object.Get();
            pBlob->AddRef();
            return pBlob;
        }
    }

    // 前回の起動時の結果を使用（参照ファイルが変わっていない物）
    const std::string diskKey = ConvertString(cacheKey + L"|" + kOptimizeOption);
    if (!timeError)
    {
        CachedShader entry;
        if (LoadFromDisk(diskKey, entry))
        {
            ++cacheHits_;
            entry.writeTime = writeTime;
            if (ppReflection)
            {
                CreateReflectionFromCache(entry, ppReflection);
            }
            IDxcBlob *pBlob = entry.object.Get();
            pBlob->AddRef();
            cache_[cacheKey] = std::move(entry);
            return pBlob;
        }
    }
    ++cacheMisses_;

    // コンパイル開始をログに出力
    Log(ConvertString(std::format(L"Begin CompileShader, path:{}, profile:{}\n", filePath, profile)));

    // hlsl ファイルを読み込み
    IDxcBlobEncoding *shaderSource = nullptr;
    HRESULT hr = pDxcUtils_->LoadFile(filePath.c_str(), nullptr, &shaderSource);
    if (FAILED(hr) || !shaderSource)
    {
        // 読めなければダイアログで通知して停止
        AssetReport::Failed("シェーダー", ConvertString(filePath));
        const std::wstring message = L"シェーダーが見つかりません:\n" + filePath + L"\n\nシェーダーが無いとエンジンを続けられません。";
        MessageBoxW(nullptr, message.c_str(), L"Hagine", MB_OK | MB_ICONERROR);
        assert(SUCCEEDED(hr));
        return nullptr;
    }
    // 読み込んだ内容を設定
    DxcBuffer shaderSourceBuffer;
    shaderSourceBuffer.Ptr = shaderSource->GetBufferPointer();
    shaderSourceBuffer.Size = shaderSource->GetBufferSize();
    shaderSourceBuffer.Encoding = DXC_CP_UTF8;

    LPCWSTR arguments[] = {
        filePath.c_str(),         // コンパイル対象の hlsl ファイル名
        L"-E", L"main",           // エントリーポイント
        L"-T", profile,           // プロファイル
        L"-Zi", L"-Qembed_debug", // デバッグ情報の埋め込み
        kOptimizeOption,          // 最適化レベル
        L"-Zpr",                  // 行優先のメモリレイアウト
    };

    // 読み込んだ include ファイルを記録しながらコンパイル
    IncludeRecorder includeRecorder(pIncludeHandler_);
    IDxcResult *shaderResult = nullptr;
    hr = pDxcCompiler_->Compile(
        &shaderSourceBuffer,        // 読み込んだファイル
        arguments,                  // コンパイルオプション
        _countof(arguments),        // コンパイルオプションの数
        &includeRecorder,           // include ハンドラ
        IID_PPV_ARGS(&shaderResult) // コンパイル結果
    );
    // DXC の呼び出し失敗
    assert(SUCCEEDED(hr));

    // 警告・エラーをログに出力して停止
    IDxcBlobUtf8 *shaderError = nullptr;
    shaderResult->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&shaderError), nullptr);
    if (shaderError != nullptr && shaderError->GetStringLength() != 0)
    {
        Log(shaderError->GetStringPointer());
        assert(false);
    }
    // 実行用のバイナリを取得
    IDxcBlob *shaderBlob = nullptr;
    hr = shaderResult->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&shaderBlob), nullptr);
    assert(SUCCEEDED(hr));

    // リフレクションの元データを保持（ルートシグネチャの自動生成用）
    CachedShader entry;
    entry.writeTime = writeTime;
    entry.object = shaderBlob;
    {
        IDxcBlob *reflectionBlob = nullptr;
        hr = shaderResult->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&reflectionBlob), nullptr);
        if (SUCCEEDED(hr) && reflectionBlob)
        {
            entry.reflectionData.Attach(reflectionBlob);
        }
    }
    if (ppReflection)
    {
        CreateReflectionFromCache(entry, ppReflection);
    }
    if (!timeError)
    {
        // コンパイル結果をファイルへ保存
        std::vector<std::string> dependencyPaths = {ConvertString(filePath)};
        dependencyPaths.insert(dependencyPaths.end(), includeRecorder.GetPaths().begin(), includeRecorder.GetPaths().end());
        SaveToDisk(diskKey, dependencyPaths, entry);
        cache_[cacheKey] = std::move(entry);
    }

    // 成功をログに出力
    Log(ConvertString(std::format(L"Compile Succeeded, path:{}, profile:{}\n", filePath, profile)));
    // 不要になったリソースを解放
    if (shaderError)
    {
        shaderError->Release();
    }
    shaderSource->Release();
    shaderResult->Release();
    // 実行用のバイナリを返却
    return shaderBlob;
}

void ShaderCompiler::CreateReflectionFromCache(const CachedShader &cached, ID3D12ShaderReflection **ppReflection)
{
    *ppReflection = nullptr;
    if (!cached.reflectionData)
    {
        return;
    }
    DxcBuffer reflectionBuffer{};
    reflectionBuffer.Ptr = cached.reflectionData->GetBufferPointer();
    reflectionBuffer.Size = cached.reflectionData->GetBufferSize();
    reflectionBuffer.Encoding = DXC_CP_ACP;
    const HRESULT hr = pDxcUtils_->CreateReflection(&reflectionBuffer, IID_PPV_ARGS(ppReflection));
    assert(SUCCEEDED(hr) && "シェーダーリフレクションの生成に失敗");
    (void)hr;
}

bool ShaderCompiler::LoadFromDisk(const std::string &key, CachedShader &outEntry)
{
    AssetCache::Reader reader;
    if (!reader.Open(AssetCache::PathFor("shaders", key), kShaderKind, kShaderVersion))
    {
        return false;
    }
    std::vector<uint8_t> object;
    std::vector<uint8_t> reflection;
    if (!reader.PodVector(object) || !reader.PodVector(reflection) || !reader.AtEnd() || object.empty())
    {
        return false;
    }

    // 読み込んだバイト列から DXC のバイナリを作成
    Microsoft::WRL::ComPtr<IDxcBlobEncoding> objectBlob;
    if (FAILED(pDxcUtils_->CreateBlob(object.data(), static_cast<UINT32>(object.size()), DXC_CP_ACP, &objectBlob)))
    {
        return false;
    }
    outEntry.object = objectBlob;
    if (!reflection.empty())
    {
        Microsoft::WRL::ComPtr<IDxcBlobEncoding> reflectionBlob;
        if (FAILED(pDxcUtils_->CreateBlob(reflection.data(), static_cast<UINT32>(reflection.size()), DXC_CP_ACP, &reflectionBlob)))
        {
            return false;
        }
        outEntry.reflectionData = reflectionBlob;
    }
    return true;
}

void ShaderCompiler::SaveToDisk(const std::string &key, const std::vector<std::string> &dependencyPaths, const CachedShader &entry)
{
    // 実行用のバイナリとリフレクションの元データを書き込み
    auto toBytes = [](IDxcBlob *blob) {
        std::vector<uint8_t> bytes;
        if (blob)
        {
            const auto *data = static_cast<const uint8_t *>(blob->GetBufferPointer());
            bytes.assign(data, data + blob->GetBufferSize());
        }
        return bytes;
    };
    AssetCache::Writer writer;
    writer.PodVector(toBytes(entry.object.Get()));
    writer.PodVector(toBytes(entry.reflectionData.Get()));

    // 参照したファイルの状態を記録
    std::vector<AssetCache::Dependency> dependencies;
    dependencies.reserve(dependencyPaths.size());
    for (const std::string &path : dependencyPaths)
    {
        dependencies.push_back(AssetCache::Capture(path));
    }
    writer.Save(AssetCache::PathFor("shaders", key), kShaderKind, kShaderVersion, dependencies);
}

void ShaderCompiler::ClearCache()
{
    cache_.clear();
}

void ShaderCompiler::GetCacheStats(size_t &outHits, size_t &outMisses, size_t &outEntries) const
{
    outHits = cacheHits_;
    outMisses = cacheMisses_;
    outEntries = cache_.size();
}

bool ShaderCompiler::TryCompile(const std::wstring &filePath, const wchar_t *profile, std::string *outError)
{
    if (outError)
    {
        outError->clear();
    }

    IDxcBlobEncoding *shaderSource = nullptr;
    HRESULT hr = pDxcUtils_->LoadFile(filePath.c_str(), nullptr, &shaderSource);
    if (FAILED(hr) || !shaderSource)
    {
        if (outError)
        {
            *outError = "ファイルを読めませんでした";
        }
        return false;
    }

    DxcBuffer shaderSourceBuffer;
    shaderSourceBuffer.Ptr = shaderSource->GetBufferPointer();
    shaderSourceBuffer.Size = shaderSource->GetBufferSize();
    shaderSourceBuffer.Encoding = DXC_CP_UTF8;

    // Compile と同じオプションを使用
    LPCWSTR arguments[] = {
        filePath.c_str(),
        L"-E", L"main",
        L"-T", profile,
        L"-Zi", L"-Qembed_debug",
        kOptimizeOption,
        L"-Zpr",
    };

    IDxcResult *shaderResult = nullptr;
    hr = pDxcCompiler_->Compile(&shaderSourceBuffer, arguments, _countof(arguments),
                                pIncludeHandler_, IID_PPV_ARGS(&shaderResult));
    shaderSource->Release();
    if (FAILED(hr) || !shaderResult)
    {
        if (outError)
        {
            *outError = "DXCの呼び出しに失敗しました";
        }
        if (shaderResult)
        {
            shaderResult->Release();
        }
        return false;
    }

    // 警告・エラーがあれば失敗
    bool succeeded = true;
    IDxcBlobUtf8 *shaderError = nullptr;
    shaderResult->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&shaderError), nullptr);
    if (shaderError != nullptr && shaderError->GetStringLength() != 0)
    {
        if (outError)
        {
            *outError = shaderError->GetStringPointer();
        }
        succeeded = false;
    }
    if (shaderError)
    {
        shaderError->Release();
    }
    shaderResult->Release();
    return succeeded;
}

IDxcBlob *ShaderCompiler::CompileSource(const std::string &source, const std::wstring &virtualPath, const wchar_t *profile,
                                        ID3D12ShaderReflection **ppReflection, std::string &outError)
{
    outError.clear();
    if (ppReflection)
    {
        *ppReflection = nullptr;
    }

    DxcBuffer sourceBuffer{};
    sourceBuffer.Ptr = source.data();
    sourceBuffer.Size = source.size();
    sourceBuffer.Encoding = DXC_CP_UTF8;

    // #include の検索フォルダ
    const std::wstring includeDirectory = std::filesystem::path(virtualPath).parent_path().wstring();
    LPCWSTR arguments[] = {
        virtualPath.c_str(),
        L"-E", L"main",
        L"-T", profile,
        L"-I", includeDirectory.c_str(),
        L"-Zi", L"-Qembed_debug",
        kOptimizeOption,
        L"-Zpr",
    };

    IDxcResult *shaderResult = nullptr;
    HRESULT hr = pDxcCompiler_->Compile(&sourceBuffer, arguments, _countof(arguments), pIncludeHandler_,
                                        IID_PPV_ARGS(&shaderResult));
    if (FAILED(hr) || !shaderResult)
    {
        outError = "DXCの呼び出しに失敗しました";
        if (shaderResult)
        {
            shaderResult->Release();
        }
        return nullptr;
    }

    // 警告・エラーがあれば失敗
    IDxcBlobUtf8 *shaderError = nullptr;
    shaderResult->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&shaderError), nullptr);
    if (shaderError != nullptr && shaderError->GetStringLength() != 0)
    {
        outError = shaderError->GetStringPointer();
        shaderError->Release();
        shaderResult->Release();
        return nullptr;
    }
    if (shaderError)
    {
        shaderError->Release();
    }

    IDxcBlob *shaderBlob = nullptr;
    hr = shaderResult->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&shaderBlob), nullptr);
    if (FAILED(hr) || !shaderBlob)
    {
        outError = "コンパイル結果を取り出せませんでした";
        shaderResult->Release();
        return nullptr;
    }

    if (ppReflection)
    {
        IDxcBlob *reflectionBlob = nullptr;
        hr = shaderResult->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&reflectionBlob), nullptr);
        if (SUCCEEDED(hr) && reflectionBlob)
        {
            DxcBuffer reflectionBuffer{};
            reflectionBuffer.Ptr = reflectionBlob->GetBufferPointer();
            reflectionBuffer.Size = reflectionBlob->GetBufferSize();
            reflectionBuffer.Encoding = DXC_CP_ACP;
            pDxcUtils_->CreateReflection(&reflectionBuffer, IID_PPV_ARGS(ppReflection));
            reflectionBlob->Release();
        }
    }

    shaderResult->Release();
    return shaderBlob;
}
} // namespace Hagine
