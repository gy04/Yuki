#pragma once
#include "island_tools_data.h"
#include <shlobj.h>
#include <wrl/client.h>

namespace lume::platform::windows {
class IslandDrop final : public IDropTarget {
public:
    using Handler=std::function<bool(int,UINT,IslandClip*)>;
    HWND window=nullptr;
    Handler handle;
    ULONG refs=1;
    UINT format=0;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** out) override{
        if(!out)return E_POINTER;*out=nullptr;
        if(iid!=IID_IUnknown&&iid!=IID_IDropTarget)return E_NOINTERFACE;
        *out=static_cast<IDropTarget*>(this);AddRef();return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override{return InterlockedIncrement(&refs);}
    ULONG STDMETHODCALLTYPE Release() override{auto n=InterlockedDecrement(&refs);if(!n)delete this;return n;}
    static FORMATETC Format(UINT fmt){return {static_cast<CLIPFORMAT>(fmt),nullptr,DVASPECT_CONTENT,-1,TYMED_HGLOBAL};}
    static UINT Choose(IDataObject* data){
        if(!data)return 0;
        auto blocked=Format(RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing"));
        if(data->QueryGetData(&blocked)==S_OK)return 0;
        auto history=Format(RegisterClipboardFormatW(L"CanIncludeInClipboardHistory"));
        STGMEDIUM med{};
        if(data->QueryGetData(&history)==S_OK&&SUCCEEDED(data->GetData(&history,&med))){
            bool skip=false;
            if(med.tymed==TYMED_HGLOBAL&&GlobalSize(med.hGlobal)>=sizeof(DWORD)){
                if(auto p=GlobalLock(med.hGlobal)){skip=!*static_cast<const DWORD*>(p);GlobalUnlock(med.hGlobal);}
            }
            ReleaseStgMedium(&med);if(skip)return 0;
        }
        const UINT formats[]={CF_HDROP,RegisterClipboardFormatW(L"PNG"),CF_DIBV5,CF_DIB,CF_UNICODETEXT};
        for(auto id:formats){auto fmt=Format(id);if(id&&data->QueryGetData(&fmt)==S_OK)return id;}
        return 0;
    }
    static bool Read(IDataObject* data,UINT id,IslandClip& clip){
        auto fmt=Format(id);STGMEDIUM med{};
        if(!data||!id||FAILED(data->GetData(&fmt,&med)))return false;
        struct ReleaseMedium{STGMEDIUM* m;~ReleaseMedium(){ReleaseStgMedium(m);}}guard{&med};
        if(med.tymed!=TYMED_HGLOBAL||!med.hGlobal)return false;
        const auto bytes=GlobalSize(med.hGlobal);
        if(!bytes||bytes>64u*1024*1024)return false;
        if(id==CF_HDROP){
            auto drop=static_cast<HDROP>(med.hGlobal);
            auto n=DragQueryFileW(drop,0xffffffff,nullptr,0);
            if(!n||n>200)return false;
            clip.kind=IslandClip::Kind::Files;
            for(UINT i=0;i<n;i++){
                auto length=DragQueryFileW(drop,i,nullptr,0);
                if(!length||length>32760)return false;
                std::wstring path(length+1,0);
                if(DragQueryFileW(drop,i,path.data(),length+1)!=length)return false;
                path.resize(length);clip.files.push_back(std::move(path));
            }
            return true;
        }
        auto p=GlobalLock(med.hGlobal);if(!p)return false;
        struct Unlock{HGLOBAL h;~Unlock(){GlobalUnlock(h);}}unlock{med.hGlobal};
        if(id==CF_UNICODETEXT){
            auto begin=static_cast<const wchar_t*>(p);
            auto end=begin+std::min<std::size_t>(bytes/2,IslandTextLimit+1);
            auto last=std::find(begin,end,L'\0');if(last==begin||last==end)return false;
            clip.text.assign(begin,last);return true;
        }
        clip.kind=IslandClip::Kind::Image;
        clip.imageType=id==CF_DIB?IslandClip::ImageType::Dib:id==CF_DIBV5?IslandClip::ImageType::DibV5:IslandClip::ImageType::Png;
        auto start=static_cast<const unsigned char*>(p);clip.image.assign(start,start+bytes);
        return PrepareIslandImage(clip);
    }
    static DWORD Effect(UINT id,DWORD allowed){
        if(!id)return DROPEFFECT_NONE;
        if(allowed&DROPEFFECT_COPY)return DROPEFFECT_COPY;
        return id==CF_HDROP?(allowed&DROPEFFECT_LINK):DROPEFFECT_NONE;
    }
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data,DWORD,POINTL,DWORD* effect) override{
        if(!effect)return E_POINTER;
        try{
            format=Choose(data);
            auto cb=handle;
            if(!Effect(format,*effect)||!cb||!cb(1,format,nullptr))format=0;
            *effect=Effect(format,*effect);
        }catch(...){format=0;*effect=0;}
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD,POINTL,DWORD* effect) override{
        if(!effect)return E_POINTER;
        *effect=Effect(format,*effect);return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override{
        try{auto cb=handle;if(cb&&format)cb(0,format,nullptr);}catch(...){}
        format=0;return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data,DWORD,POINTL,DWORD* effect) override{
        if(!effect)return E_POINTER;
        const auto allowed=Effect(format,*effect);*effect=0;
        try{IslandClip clip;if(allowed&&Read(data,format,clip)){
            auto cb=handle;if(cb&&cb(2,format,&clip))*effect=allowed;
        }}catch(...){}
        return DragLeave();
    }
};
class IslandDropRegistration{
    IslandDrop* target=nullptr;
public:
    ~IslandDropRegistration(){Detach();}
    bool Attach(HWND hwnd,IslandDrop::Handler cb){
        Detach();auto t=new IslandDrop;t->handle=std::move(cb);t->window=hwnd;
        if(FAILED(RegisterDragDrop(hwnd,t))){t->Release();return false;}
        target=t;return true;
    }
    void Detach(){
        auto t=target;target=nullptr;if(!t)return;
        t->handle={};RevokeDragDrop(t->window);t->Release();
    }
};
inline Microsoft::WRL::ComPtr<IDataObject> IslandDragObject(const IslandClip& clip,std::filesystem::path* exportPath=nullptr){
    Microsoft::WRL::ComPtr<IDataObject> data;
    if(FAILED(SHCreateDataObject(nullptr,0,nullptr,nullptr,IID_PPV_ARGS(data.GetAddressOf()))))return {};
    const auto put=[&](UINT id,const void* src,size_t bytes){
        if(!src||!bytes)return false;
        auto fmt=IslandDrop::Format(id);STGMEDIUM med{};med.tymed=TYMED_HGLOBAL;med.hGlobal=GlobalAlloc(GMEM_MOVEABLE|GMEM_ZEROINIT,bytes);
        auto p=med.hGlobal?GlobalLock(med.hGlobal):nullptr;
        if(!p){if(med.hGlobal)GlobalFree(med.hGlobal);return false;}
        std::memcpy(p,src,bytes);GlobalUnlock(med.hGlobal);
        if(SUCCEEDED(data->SetData(&fmt,&med,TRUE)))return true;
        ReleaseStgMedium(&med);return false;
    };
    if(clip.kind==IslandClip::Kind::Text){
        if(!put(CF_UNICODETEXT,clip.text.c_str(),(clip.text.size()+1)*sizeof(wchar_t)))return {};
    }else if(clip.kind==IslandClip::Kind::Image){
        const auto bytes=clip.ImageData();
        if(exportPath){
            *exportPath=ExportIslandDragImage(bytes,clip.imageType);
            if(!exportPath->empty()){
                const auto& path=exportPath->native();
                std::vector<BYTE> payload(sizeof(DROPFILES)+(path.size()+2)*sizeof(wchar_t),0);
                DROPFILES header{};
                header.pFiles=sizeof(header);
                header.fWide=TRUE;
                std::memcpy(payload.data(),&header,sizeof(header));
                std::memcpy(payload.data()+sizeof(header),path.data(),path.size()*sizeof(wchar_t));
                if(put(CF_HDROP,payload.data(),payload.size())){
                    const DWORD effect=DROPEFFECT_COPY;
                    put(RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT),&effect,sizeof(effect));
                }
            }
        }
        const UINT id=clip.imageType==IslandClip::ImageType::Png?RegisterClipboardFormatW(L"PNG"):clip.imageType==IslandClip::ImageType::DibV5?CF_DIBV5:CF_DIB;
        if(!put(id,bytes.data(),bytes.size()))return {};
        if(clip.imageType==IslandClip::ImageType::Png){const auto dib=IslandPngDib(bytes);put(CF_DIBV5,dib.data(),dib.size());}
    }else return {};
    return data;
}
}

