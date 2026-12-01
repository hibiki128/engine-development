#include "ShaderCompiler.h"
#include "cassert"
#include "format"
#include <asset/AssetReport.h>
#include <debug/log/Logger.h>
#include <string/StringUtility.h>

namespace Hagine {
using namespace Logger;
using namespace StringUtility;

void ShaderCompiler::Initialize()
{
    HRESULT hr;

    // dxcCompilerを初期化
    hr = DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&pDxcUtils_));
    assert(SUCCEEDED(hr));
    hr = DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&pDxcCompiler_));
    assert(SUCCEEDED(hr));

    // 現時点でincludeはしないが、includeに対応するための設定を行っておく
    hr = pDxcUtils_->CreateDefaultIncludeHandler(&pIncludeHandler_);
    assert(SUCCEEDED(hr));
}

void ShaderCompiler::Finalize()
{
    // 控えているバイナリは DXC が作った物なので、DXC を手放す前に捨てる
    cache_.clear();
    // ComPtrではなく生ポインタで保持しているため手動でReleaseが必要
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

    // 同じファイル・同じプロファイルで、ファイルが書き換わっていなければ前の結果を使い回す。
    // 返すバイナリは呼び出し側が Release してよいよう、参照を1つ足して渡す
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
    ++cacheMisses_;

    // これからシェーダーをコンパイルする旨をログに出す
    Log(ConvertString(std::format(L"Begin CompileShader, path:{}, profile:{}\n", filePath, profile)));
    // hlslファイルを読む
    IDxcBlobEncoding *shaderSource = nullptr;
    HRESULT hr = pDxcUtils_->LoadFile(filePath.c_str(), nullptr, &shaderSource);
    if (FAILED(hr) || !shaderSource)
    {
        // シェーダーが無いとパイプラインを作れず続けられないので、ここだけは止める。
        // 起動中で画面の通知はまだ出せないため、どのファイルかをダイアログで知らせてから止める
        AssetReport::Failed("シェーダー", ConvertString(filePath));
        const std::wstring message = L"シェーダーが見つかりません:\n" + filePath + L"\n\nシェーダーが無いとエンジンを続けられません。";
        MessageBoxW(nullptr, message.c_str(), L"Hagine", MB_OK | MB_ICONERROR);
        assert(SUCCEEDED(hr));
        return nullptr;
    }
    // 読み込んだファイルの内容を設定する
    DxcBuffer shaderSourceBuffer;
    shaderSourceBuffer.Ptr = shaderSource->GetBufferPointer();
    shaderSourceBuffer.Size = shaderSource->GetBufferSize();
    shaderSourceBuffer.Encoding = DXC_CP_UTF8; // UTF8の文字コードであることを通知

    // 最適化の指定。
    // Debug ビルドではシェーダーデバッガで追えるように -Od（最適化なし）のままにし、
    // それ以外では -O3 を掛ける。ポストエフェクトのような重いループでは差が大きい。
#ifdef _DEBUG
    const wchar_t *optimizeOption = L"-Od";
#else
    const wchar_t *optimizeOption = L"-O3";
#endif

    LPCWSTR arguments[] = {
        filePath.c_str(),         // コンパイル対象のhlslファイル名
        L"-E", L"main",           // エントリーポイントの指定。基本的にmain以外にはしない
        L"-T", profile,           // ShaderProfileの設定
        L"-Zi", L"-Qembed_debug", // デバッグ用の情報を埋め込む
        optimizeOption,           // 最適化レベル
        L"-Zpr",                  // メモリレイアウトは行優先
    };
    // 実際にShaderをコンパイルする
    IDxcResult *shaderResult = nullptr;
    hr = pDxcCompiler_->Compile(
        &shaderSourceBuffer,        // 読み込んだファイル
        arguments,                  // コンパイルオプション
        _countof(arguments),        // コンパイルオプションの数
        pIncludeHandler_,            // includeが含まれた諸々
        IID_PPV_ARGS(&shaderResult) // コンパイル結果
    );
    // コンパイルエラーではなくdxcが起動できないなど致命的な状況
    assert(SUCCEEDED(hr));

    // 警告・エラーが出てたらログに出して止める
    IDxcBlobUtf8 *shaderError = nullptr;
    shaderResult->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&shaderError), nullptr);
    if (shaderError != nullptr && shaderError->GetStringLength() != 0)
    {
        Log(shaderError->GetStringPointer());
        // 警告・エラーダメゼッタイ
        assert(false);
    }
    // コンパイル結果から実行用のバイナリ部分を取得
    IDxcBlob *shaderBlob = nullptr;
    hr = shaderResult->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&shaderBlob), nullptr);
    assert(SUCCEEDED(hr));

    // リフレクション（シェーダーが宣言しているリソース一覧）の元データを取り出す。
    // これを使ってルートシグネチャを自動生成する。今は要らなくても、使い回したときに
    // リフレクションを求められることがあるので控えておく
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
        cache_[cacheKey] = std::move(entry);
    }

    // 成功したログを出す
    Log(ConvertString(std::format(L"Compile Succeeded, path:{}, profile:{}\n", filePath, profile)));
    // もう使わないリソースを解放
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

    // 本番の Compile と同じ指定で通るかを見る必要があるので、オプションは揃えておく
#ifdef _DEBUG
    const wchar_t *optimizeOption = L"-Od";
#else
    const wchar_t *optimizeOption = L"-O3";
#endif

    LPCWSTR arguments[] = {
        filePath.c_str(),
        L"-E", L"main",
        L"-T", profile,
        L"-Zi", L"-Qembed_debug",
        optimizeOption,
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

    // 本番の Compile は警告でも止めるので、ここでも「メッセージが出たら失敗」で揃える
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

#ifdef _DEBUG
    const wchar_t *optimizeOption = L"-Od";
#else
    const wchar_t *optimizeOption = L"-O3";
#endif
    // #include は置き場所とみなすフォルダから探す
    const std::wstring includeDirectory = std::filesystem::path(virtualPath).parent_path().wstring();
    LPCWSTR arguments[] = {
        virtualPath.c_str(),
        L"-E", L"main",
        L"-T", profile,
        L"-I", includeDirectory.c_str(),
        L"-Zi", L"-Qembed_debug",
        optimizeOption,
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

    // 警告もエラー扱い（ファイルからのコンパイルと揃える）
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
