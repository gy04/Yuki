// Fallback for desktop hosts which do not provide WGC frames. Only read
// the user's current local image. No display capture or disk image copies.
struct StillBackdrop {
  ComPtr<ID3D11ShaderResourceView> view;
  ULONGLONG checkAt=0;
  std::wstring filename;
  FILETIME stamp{};
  UINT w=0,h=0;
  bool Refresh(ID3D11Device* device) {
    auto now=GetTickCount64();
    if(now<checkAt)return false;
    checkAt=now+3500;
    wchar_t path[32768]{};
    WIN32_FILE_ATTRIBUTE_DATA attributes{};
    const bool local=SystemParametersInfoW(SPI_GETDESKWALLPAPER,32768,path,0)&&
      path[0]&&path[1]==L':'&&GetFileAttributesExW(path,GetFileExInfoStandard,&attributes);
    if(!local){bool had=view!=nullptr;view.Reset();filename.clear();return had;}
    if(filename==path&&!CompareFileTime(&stamp,&attributes.ftLastWriteTime))return false;
    filename=path;stamp=attributes.ftLastWriteTime;view.Reset();
    ComPtr<IWICImagingFactory> f;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> format;
    ComPtr<IWICBitmapScaler> scale;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&f)))||
       FAILED(f->CreateDecoderFromFilename(path,nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&decoder))||
       FAILED(decoder->GetFrame(0,&frame))||FAILED(frame->GetSize(&w,&h))||!w||!h||w>32768||h>32768||
       UINT64(w)*h>120000000)return true;
    IWICBitmapSource* source=frame.Get();
    auto longest=(std::max)(w,h);
    if(longest>2048){
      w=(std::max)(1u,w*2048/longest);h=(std::max)(1u,h*2048/longest);
      if(FAILED(f->CreateBitmapScaler(&scale))||FAILED(scale->Initialize(frame.Get(),w,h,WICBitmapInterpolationModeLinear)))return true;
      source=scale.Get();
    }
    if(FAILED(f->CreateFormatConverter(&format))||FAILED(format->Initialize(source,GUID_WICPixelFormat32bppPBGRA,
        WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)))return true;
    std::vector<BYTE> pixels(size_t(w)*h*4);
    if(FAILED(format->CopyPixels(nullptr,w*4,UINT(pixels.size()),pixels.data())))return true;
    D3D11_TEXTURE2D_DESC d{};d.Width=w;d.Height=h;d.MipLevels=d.ArraySize=1;
    d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;d.SampleDesc.Count=1;d.Usage=D3D11_USAGE_IMMUTABLE;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data{pixels.data(),w*4,0};ComPtr<ID3D11Texture2D> texture;
    if(SUCCEEDED(device->CreateTexture2D(&d,&data,&texture)))
      device->CreateShaderResourceView(texture.Get(),nullptr,&view);
    if(view)LogNative("StillBackdropReady",S_OK);
    return true;
  }
  void Draw(ID3D11DeviceContext* ctx,const RECT& lens,int left,int top){
    MONITORINFO m{sizeof(m)};
    if(!view||!GetMonitorInfoW(MonitorFromRect(&lens,MONITOR_DEFAULTTONEAREST),&m))return;
    const RECT& r=m.rcMonitor;
    float width=float(r.right-r.left),height=float(r.bottom-r.top);
    float fit=(std::max)(width/w,height/h);
    D3D11_VIEWPORT vp{r.left-left+(width-w*fit)*.5f,r.top-top+(height-h*fit)*.5f,w*fit,h*fit,0,1};
    ctx->RSSetViewports(1,&vp);ctx->PSSetShaderResources(0,1,view.GetAddressOf());ctx->Draw(3,0);
    ID3D11ShaderResourceView* empty=nullptr;ctx->PSSetShaderResources(0,1,&empty);
  }
};
