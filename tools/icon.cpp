#include "../src/base.h"
#include <cstdio>

int main(){
    gp::GdiplusStartupInput init;ULONG_PTR token=0;
    if(gp::GdiplusStartup(&token,&init,nullptr)!=gp::Ok)return 1;
    auto file=fopen("build/StageLite.ico","wb");if(!file)return 1;
    constexpr int sizes[]={16,20,24,32,40,48,64,128,256};
    const WORD n=std::size(sizes);
    WORD head[]={0,1,n};fwrite(head,1,6,file);
    DWORD offset=6+n*16;
    int index=0;
    const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
    for(int z:sizes){
        vector<DWORD> pixels(z*z,0);
        gp::Bitmap bitmap(z,z,z*4,PixelFormat32bppARGB,(BYTE*)pixels.data());
        {
            gp::Graphics g(&bitmap);g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
            g.Clear(0);mark(g,z*.02f,z*.02f,z*.96f);
        }
        fseek(file,offset,SEEK_SET);
        if(z>=64){
            IStream* stream=nullptr;
            if(FAILED(CreateStreamOnHGlobal(nullptr,TRUE,&stream)))return 2;
            if(bitmap.Save(stream,&png,nullptr)!=gp::Ok)return 3;
            STATSTG st{};stream->Stat(&st,STATFLAG_NONAME);
            stream->Seek({},STREAM_SEEK_SET,nullptr);
            vector<BYTE> bytes(st.cbSize.LowPart);
            ULONG read=0;stream->Read(bytes.data(),st.cbSize.LowPart,&read);stream->Release();
            fwrite(bytes.data(),1,read,file);
        }else{
            BITMAPINFOHEADER bi{};bi.biSize=40;bi.biWidth=z;bi.biHeight=2*z;
            bi.biPlanes=1;bi.biBitCount=32;bi.biSizeImage=z*z*4;
            fwrite(&bi,40,1,file);
            for(int y=z-1;y>=0;y--)fwrite(pixels.data()+z*y,4,z,file);
            vector<DWORD> mask(z*((z+31)/32));fwrite(mask.data(),4,mask.size(),file);
        }
        DWORD len=ftell(file)-offset;
        fseek(file,6+index++*16,SEEK_SET);
        BYTE entry[4]={(BYTE)z,(BYTE)z,0,0};fwrite(entry,4,1,file);
        WORD data[]={1,32};fwrite(data,4,1,file);
        fwrite(&len,4,1,file);fwrite(&offset,4,1,file);offset+=len;
    }
    fclose(file);gp::GdiplusShutdown(token);
}
