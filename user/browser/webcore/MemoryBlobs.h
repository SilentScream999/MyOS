#pragma once
#include "BlobRegistry.h"
#include "BlobPart.h"
#include "BlobDataFileReference.h"
#include "SecurityOrigin.h"
#include "SecurityOriginData.h"
#include "SharedBuffer.h"
#include <wtf/HashMap.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/CompletionHandler.h>
#include <algorithm>

namespace WebCore {
// Process-local byte storage. No file-backed blobs or temporary files.
class MemoryBlobs final : public BlobRegistry {
    struct Entry {
        RefPtr<SharedBuffer> data;
        String type;
        std::optional<SecurityOriginData> top;
        unsigned references=1;
    };
    HashMap<String,Entry> entries;
    bool permitted(const Entry& entry,const std::optional<SecurityOriginData>& top) const
    {
        return !entry.top || entry.top==top;
    }
public:
    RefPtr<SharedBuffer> data(const URL& url,const SecurityOrigin& caller)
    {
        if(!caller.isSameOriginAs(SecurityOrigin::create(url).get())) return nullptr;
        auto it=entries.find(url.string());
        if(it==entries.end()) return nullptr;
        return it->value.data;
    }
    void registerInternalFileBlobURL(const URL&,Ref<BlobDataFileReference>&&,const String&,const String&) final { }
    void registerInternalBlobURL(const URL& url,Vector<BlobPart>&& parts,const String& type) final
    {
        Vector<uint8_t> bytes;
        for(auto& part:parts){
            if(part.type()==BlobPart::Type::Data){
                auto data=part.takeData();
                if(data.size()>64*1024*1024-bytes.size()) return;
                bytes.appendVector(WTF::move(data));
            }else{
                auto it=entries.find(part.url().string());
                if(it==entries.end()||!it->value.data) return;
                auto data=it->value.data->span();
                if(data.size()>64*1024*1024-bytes.size()) return;
                bytes.append(data);
            }
        }
        entries.set(url.string(),Entry{SharedBuffer::create(WTF::move(bytes)),type,std::nullopt,1});
    }
    void registerBlobURL(const URL& url,const URL& source,const PolicyContainer&,const std::optional<SecurityOriginData>& top) final
    {
        auto it=entries.find(source.string());
        if(it!=entries.end())
            entries.set(url.string(),Entry{it->value.data,it->value.type,top,1});
    }
    void registerInternalBlobURLOptionallyFileBacked(const URL& url,const URL& source,RefPtr<BlobDataFileReference>&&,const String& type) final
    {
        auto it=entries.find(source.string());
        if(it!=entries.end()) entries.set(url.string(),Entry{it->value.data,type,std::nullopt,1});
    }
    void registerInternalBlobURLForSlice(const URL& url,const URL& source,long long start,long long end,const String& type) final
    {
        auto it=entries.find(source.string());
        if(it==entries.end()||!it->value.data) return;
        long long size=it->value.data->size();
        start=std::clamp(start<0?size+start:start,0ll,size);
        end=std::clamp(end<0?size+end:end,0ll,size);
        auto span=it->value.data->span().subspan(start,std::max(0ll,end-start));
        entries.set(url.string(),Entry{SharedBuffer::create(span),type,std::nullopt,1});
    }
    void unregisterBlobURL(const URL& url,const std::optional<SecurityOriginData>& top) final
    {
        auto it=entries.find(url.string());
        if(it!=entries.end()&&permitted(it->value,top)&&!--it->value.references) entries.remove(it);
    }
    void registerBlobURLHandle(const URL& url,const std::optional<SecurityOriginData>& top) final
    {
        auto it=entries.find(url.string());
        if(it!=entries.end()&&permitted(it->value,top)) ++it->value.references;
    }
    void unregisterBlobURLHandle(const URL& url,const std::optional<SecurityOriginData>& top) final
    {
        unregisterBlobURL(url,top);
    }
    String blobType(const URL& url) final
    {
        auto it=entries.find(url.string());
        return it==entries.end()?String{}:it->value.type;
    }
    unsigned long long blobSize(const URL& url) final
    {
        auto it=entries.find(url.string());
        return it==entries.end()||!it->value.data?0:it->value.data->size();
    }
    void writeBlobsToTemporaryFilesForIndexedDB(const Vector<String>&,CompletionHandler<void(Vector<String>&&)>&& done) final
    {
        done({});
    }
};
static MemoryBlobs& memoryBlobs()
{
    static NeverDestroyed<MemoryBlobs> blobs;
    return blobs.get();
}
}
