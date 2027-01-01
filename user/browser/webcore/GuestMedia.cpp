#include "config.h"
#include "GuestMedia.h"
#include "PageWire.h"
#include "MediaDecode.h"
#if ENABLE(VIDEO)
#include "ContentType.h"
#include "DestinationColorSpace.h"
#include "GraphicsContext.h"
#include "MediaPlayerPrivate.h"
#include "NativeImage.h"
#include "PlatformMediaResourceLoader.h"
#include "PlatformTimeRanges.h"
#include "ResourceRequest.h"
#include "ResourceResponse.h"
#include "VideoFrameMetadata.h"
#include "SecurityOrigin.h"
#include "SharedBuffer.h"
#include "../../audio_resampler.h"
#include "../../video/pixels.h"
#include <cairo.h>
#include <algorithm>
#include <cmath>
#include <utility>
#include <wtf/MonotonicTime.h>
#include <wtf/RefCounted.h>
#include <wtf/RunLoop.h>
#include <wtf/ThreadSafeWeakPtr.h>
#include <wtf/WeakPtr.h>

namespace WebCore {
class GuestMedia;
static Vector<GuestMedia*> players;
static uint32_t nextMediaID;
static constexpr unsigned maxPCM=262144;
static double nowMS(){return MonotonicTime::now().secondsSinceEpoch().value()*1000;}

class GuestMediaClient final : public PlatformMediaResourceClient {
public:
    explicit GuestMediaClient(GuestMedia&);
    void dataReceived(PlatformMediaResource&,const SharedBuffer&) final;
    void loadFinished(PlatformMediaResource&,const NetworkLoadMetrics&) final;
    void loadFailed(PlatformMediaResource&,const ResourceError&) final;
    void accessControlCheckFailed(PlatformMediaResource&,const ResourceError&) final;
private:
    WeakPtr<GuestMedia> owner;
};

class GuestMedia final : public MediaPlayerPrivateInterface, public RefCounted<GuestMedia>, public CanMakeWeakPtr<GuestMedia> {
public:
    explicit GuestMedia(MediaPlayer& p):player(p){
        if(players.size()<4){id=++nextMediaID;players.append(this);}
    }
    ~GuestMedia(){cancelLoad();if(id)players.removeFirst(this);}
    void ref() const final {RefCounted::ref();}
    void deref() const final {RefCounted::deref();}
    constexpr MediaPlayerType mediaPlayerType() const final {return MediaPlayerType::Wyzar;}
    String engineDescription() const final {return "Wyzar H.264/AAC/MP3/PCM"_s;}
    void load(const URL& url,const LoadOptions&) final {
        cancelLoad();address=url;network=MediaPlayer::NetworkState::Idle;
        if(!id){fail(MediaPlayer::NetworkState::FormatError);return;}
        if(preload!=MediaPlayer::Preload::None)startLoad();
    }
    void startLoad(){
        if(resource||!address.isValid())return;
        auto p=player.get();if(!p)return;
        network=MediaPlayer::NetworkState::Loading;p->networkStateChanged();
        loader=p->mediaResourceLoader();
        ResourceRequest request(URL{address});request.setHTTPMethod("GET"_s);
        resource=loader->requestResource(WTF::move(request),PlatformMediaResourceLoader::DisallowCaching);
        if(!resource){fail(MediaPlayer::NetworkState::NetworkError);return;}
        resource->setClient(adoptRef(*new GuestMediaClient(*this)));
    }
    void cancelLoad() final {
        stopAudio();playing=false;closeDecoders();
        if(resource){resource->setClient(nullptr);resource->shutdown();resource=nullptr;}
        loader=nullptr;bytes=Vector<uint8_t>();image=nullptr;nextImage=nullptr;info={};
        pcm=Vector<int16_t>();pcmBytes=0;resampler={};ranges.clear();
        audioDecoded=0;audioUnavailable=false;lastBytes=0;
        ready=MediaPlayer::ReadyState::HaveNothing;network=MediaPlayer::NetworkState::Empty;
        position=base=0;audioEOF=videoEOF=endSignaled=false;requestPlay=false;decoded=dropped=presented=delivered=0;
    }
    void prepareToPlay() final {startLoad();}
    void setPreload(MediaPlayer::Preload value) final {preload=value;if(value!=MediaPlayer::Preload::None)startLoad();}
    void append(const SharedBuffer& buffer){
        if(buffer.size()>32*1024*1024-bytes.size()){fail(MediaPlayer::NetworkState::NetworkError);return;}
        bytes.append(buffer.span());
    }
    void loaded(){
        auto p=player.get();if(!p)return;
        BrowserAV* probe=browser_av_open(bytes.span().data(),bytes.size(),3,&info);
        if(!probe){fail(MediaPlayer::NetworkState::FormatError);return;}
        if(info.width){
            browser_av_close(probe);video=browser_av_open(bytes.span().data(),bytes.size(),1,&info);
            if(info.channels){BrowserAVInfo unused{};audio=browser_av_open(bytes.span().data(),bytes.size(),2,&unused);}
            if(!video||(info.channels&&!audio)){fail(MediaPlayer::NetworkState::DecodeError);return;}
            MediaFrame frame{};int kind=browser_av_step(video,&frame);
            if(kind==1)++decoded;
            if(kind!=1||!picture(frame)){fail(MediaPlayer::NetworkState::DecodeError);return;}
        }else audio=probe;
        network=MediaPlayer::NetworkState::Loaded;ready=MediaPlayer::ReadyState::HaveEnoughData;
        ranges.clear();ranges.add(MediaTime::zeroTime(),duration());
        position=base=0;resampler={};resampler.rate=info.rate;
        p->networkStateChanged();p->sizeChanged();p->durationChanged();p->readyStateChanged();p->repaint();
        if(requestPlay)play();
    }
    void fail(MediaPlayer::NetworkState error){
        stopAudio();playing=false;closeDecoders();
        if(resource){resource->setClient(nullptr);resource->shutdown();resource=nullptr;}
        bytes=Vector<uint8_t>();image=nullptr;nextImage=nullptr;ranges.clear();
        pcm=Vector<int16_t>();pcmBytes=0;
        network=error;ready=MediaPlayer::ReadyState::HaveNothing;
        if(auto p=player.get())p->networkStateChanged();
    }
    void play() final {
        requestPlay=true;startLoad();if(ready<MediaPlayer::ReadyState::HaveCurrentData||playing)return;
        if(position>=info.duration)seek(0);
        base=position;clock=nowMS();playing=true;
        if(auto p=player.get())p->playbackStateChanged();
    }
    void pause() final {
        updatePosition();playing=requestPlay=false;stopAudio();seek(position);
        if(auto p=player.get())p->playbackStateChanged();
    }
    bool paused() const final {return !playing;}
    bool ended() const final {return ready>=MediaPlayer::ReadyState::HaveCurrentData&&position>=info.duration;}
    bool visibleVideo() const {return image && visible && inViewport;}
    bool needsTick() const {return playing&&!endSignaled&&speed!=0&&(!video||(audio&&!muted&&volume>0)||(video&&visible&&inViewport));}
    bool hasVideo() const final {return info.width;}
    bool hasAudio() const final {return info.channels;}
    FloatSize naturalSize() const final {return {float(info.width),float(info.height)};}
    void setPageIsVisible(bool value) final {visible=value;}
    void setViewportVisibility(ViewportVisibility value) final {
        bool next=value!=ViewportVisibility::NotVisible;
        if(next&&!inViewport&&video){
            updatePosition();browser_av_seek(video,position);videoEOF=false;nextImage=nullptr;
        }
        inViewport=next;
    }
    MediaTime duration() const final {return MediaTime(info.duration,1000);}
    MediaTime currentTime() const final {return MediaTime(int64_t(position),1000);}
    const PlatformTimeRanges& buffered() const final {return ranges;}
    MediaTime maxTimeSeekable() const final {return ready>=MediaPlayer::ReadyState::HaveMetadata?duration():MediaTime::zeroTime();}
    unsigned long long totalBytes() const final {return bytes.size();}
    bool didLoadingProgress() const final {bool progress=lastBytes!=bytes.size();lastBytes=bytes.size();return progress;}
    MediaPlayer::NetworkState networkState() const final {return network;}
    MediaPlayer::ReadyState readyState() const final {return ready;}
    DestinationColorSpace colorSpace() final {return DestinationColorSpace::SRGB();}
    bool didPassCORSAccessCheck() const final {return resource&&resource->didPassAccessControlCheck();}
    std::optional<bool> isCrossOrigin(const SecurityOrigin& origin) const final {return !origin.isSameOriginAs(SecurityOrigin::create(address));}
    Ref<MediaTimePromise> seekToTarget(const SeekTarget& target) final {
        double value=target.time.toDouble()*1000;
        if(!std::isfinite(value)||value<0||value>info.duration||!seek(value))
            return MediaTimePromise::createAndReject(PlatformMediaError::Cancelled);
        if(auto p=player.get())p->timeChanged();
        return MediaTimePromise::createAndResolve(currentTime());
    }
    double rate() const final {return speed;}
    void setRateDouble(double value) final {
        updatePosition();speed=value==0?0:1;seek(position);
        if(auto p=player.get())p->rateChanged();
    }
    void setVolumeDouble(double value) final {
        bool wasSilent=volume==0;updatePosition();volume=std::isfinite(value)?std::clamp(value,0.0,1.0):0;
        if(wasSilent!=(volume==0))seek(position);
    }
    void setMuted(bool value) final {if(value==muted)return;updatePosition();muted=value;seek(position);}
    void paint(GraphicsContext& context,const FloatRect& rect) final {
        if(image)context.drawNativeImage(*image,rect,{0,0,float(info.width),float(info.height)});
    }
    RefPtr<NativeImage> nativeImageForCurrentTime() final {return image;}
    unsigned decodedFrameCount() const final {return decoded;}
    unsigned droppedFrameCount() const final {return dropped;}
    void startVideoFrameMetadataGathering() final {gathering=true;}
    void stopVideoFrameMetadataGathering() final {gathering=false;}
    std::optional<VideoFrameMetadata> videoFrameMetadata() final {
        if(!gathering||!image||presented==delivered)return std::nullopt;
        delivered=presented;VideoFrameMetadata data;
        data.presentationTime=data.expectedDisplayTime=frameClock;
        data.width=image->size().width();data.height=image->size().height();
        data.mediaTime=framePTS/1000;data.presentedFrames=presented;return data;
    }
    void tick(){
        if(!needsTick()||(!video&&!audio))return;
        updatePosition();double end=nowMS()+8;
        // Audio has its own demux cursor so slow pictures cannot evict queued PCM.
        for(unsigned work=0;audio&&!muted&&volume>0&&!audioEOF&&work<12&&nowMS()<end;++work){
            if(pcmBytes&&(pcmBytes>=8192||audioDecoded>=position+180)){
                int64_t n=wyzarMediaAudio(id,1,pcm.span().data(),std::min<unsigned>(pcmBytes,WebFrame::maxAudioPacket));
                if(n<0){audioUnavailable=true;pcm.clear();pcmBytes=0;break;}
                if(!n)break;
                if(uint64_t(n)>std::min<unsigned>(pcmBytes,WebFrame::maxAudioPacket)||(n&3)){fail(MediaPlayer::NetworkState::DecodeError);return;}
                audioOutput=true;audioSubmitted+=n;
                pcm.removeAt(0,n/2);pcmBytes-=n;if(pcmBytes)break;
            }
            if(audioUnavailable||audioDecoded>=position+180)break;
            MediaFrame f{};int kind=browser_av_step(audio,&f);
            if(kind<0){fail(MediaPlayer::NetworkState::DecodeError);return;}
            if(!kind){audioEOF=true;
                if(!resampler.finish([&](int16_t l,int16_t r){pcm.append(l);pcm.append(r);return pcm.size()<=maxPCM;})){
                    fail(MediaPlayer::NetworkState::DecodeError);return;
                }
                pcmBytes=pcm.size()*2;break;
            }
            if(kind!=2){fail(MediaPlayer::NetworkState::DecodeError);return;}
            if(f.ms+int64_t(f.samples)*1000/f.rate<=position)continue;
            unsigned skip=f.ms<position?unsigned((position-f.ms)*f.rate/1000):0;
            if(resampler.rate&&resampler.rate!=unsigned(f.rate)){fail(MediaPlayer::NetworkState::DecodeError);return;}
            resampler.rate=f.rate;
            if(!audioSubmitted&&pcm.isEmpty()&&!resampler.frames){
                double gap=f.ms-base;
                if(gap>1500){fail(MediaPlayer::NetworkState::DecodeError);return;}
                if(gap>0)for(unsigned i=0;i<unsigned(gap*48);++i){pcm.append(0);pcm.append(0);}
            }
            for(unsigned i=skip;i<unsigned(f.samples);++i){
                auto sample=[&](unsigned channel){float value=f.audio[channel][i]*volume;
                    return int16_t(!std::isfinite(value)?0:value>=1?32767:value<=-1?-32768:value*32768);};
                if(!resampler.push(sample(0),sample(1),[&](int16_t l,int16_t r){pcm.append(l);pcm.append(r);return pcm.size()<=maxPCM;})){
                    fail(MediaPlayer::NetworkState::DecodeError);return;
                }
            }
            audioDecoded=f.ms+double(f.samples)*1000/f.rate;pcmBytes=pcm.size()*2;
        }
        if(pcmBytes){
            int64_t n=wyzarMediaAudio(id,1,pcm.span().data(),std::min<unsigned>(pcmBytes,WebFrame::maxAudioPacket));
            if(n>0&&uint64_t(n)<=std::min<unsigned>(pcmBytes,WebFrame::maxAudioPacket)&&!(n&3)){audioOutput=true;audioSubmitted+=n;pcm.removeAt(0,n/2);pcmBytes-=n;}
            else if(n<0){audioUnavailable=true;pcm.clear();pcmBytes=0;}
        }
        // A final short tail may be smaller than the mixer's normal start
        // threshold. Explicitly start it so its played clock can advance.
        if(audioEOF&&!pcmBytes&&audioOutput&&!audioFlushed)
            audioFlushed=wyzarMediaAudio(id,2,nullptr,0)>=0;
        if(nextImage&&nextPTS<=position){image=std::exchange(nextImage,nullptr);markFrame(nextPTS);if(auto p=player.get())p->repaint();}
        for(unsigned work=0;video&&visible&&inViewport&&!videoEOF&&!nextImage&&work<8&&nowMS()<end;++work){
            MediaFrame f{};int kind=browser_av_step(video,&f);
            if(kind<0){fail(MediaPlayer::NetworkState::DecodeError);return;}
            if(!kind){videoEOF=true;break;}
            if(kind!=1)continue;
            ++decoded;
            if(f.ms+100<position&&image){++dropped;continue;}
            if(!picture(f,f.ms>position)){fail(MediaPlayer::NetworkState::DecodeError);return;}
            if(f.ms<=position){if(auto p=player.get())p->repaint();}else nextPTS=f.ms;
        }
        if(position>=info.duration||(audioEOF&&!video&&audioOutput&&!pcmBytes
            &&wyzarMediaAudio(id,4,nullptr,0)>=int64_t(audioSubmitted))){
            // WebCore chooses between pausing and the HTML loop seek. Reporting
            // an unsolicited pause here cancels the pending loop transition.
            position=info.duration;endSignaled=true;
            if(auto p=player.get())p->timeChanged();
        }else if(auto p=player.get())p->timeChanged();
    }
private:
    friend class GuestMediaClient;
    void closeDecoders(){browser_av_close(video);browser_av_close(audio);video=audio=nullptr;}
    void stopAudio(){if(id)wyzarMediaAudio(id,0,nullptr,0);audioOutput=false;audioSubmitted=0;audioFlushed=false;}
    void updatePosition(){
        if(!playing||!speed)return;
        if(audio&&!muted&&volume>0&&!audioUnavailable&&!audioOutput)return;
        int64_t played=audioOutput?wyzarMediaAudio(id,4,nullptr,0):-1;
        position=std::min<double>(info.duration,base+(played>=0?double(played)/192:nowMS()-clock));
    }
    bool seek(double value){
        stopAudio();if(video&&browser_av_seek(video,value))return false;if(audio&&browser_av_seek(audio,value))return false;
        position=base=value;clock=nowMS();resampler={};resampler.rate=info.rate;
        audioDecoded=value;audioEOF=videoEOF=endSignaled=false;pcm.clear();pcmBytes=0;nextImage=nullptr;audioUnavailable=false;
        return true;
    }
    void markFrame(double pts){framePTS=pts;frameClock=nowMS()/1000;++presented;}
    bool picture(const MediaFrame& f,bool next=false){
        if(f.width<1||f.height<1||f.width>1920||f.height>1080||!f.planes[0]||!f.planes[1]||!f.planes[2])return false;
        auto surface=adoptRef(cairo_image_surface_create(CAIRO_FORMAT_ARGB32,f.width,f.height));
        if(cairo_surface_status(surface.get()))return false;
        int yo=f.full_range?0:16,ym=f.full_range?256:298;
        int rv=f.bt709?(f.full_range?403:459):(f.full_range?359:409);
        int gu=f.bt709?(f.full_range?48:55):(f.full_range?88:100);
        int gv=f.bt709?(f.full_range?120:136):(f.full_range?183:208);
        int bu=f.bt709?(f.full_range?475:541):(f.full_range?454:516);
        auto* pixels=cairo_image_surface_get_data(surface.get());int stride=cairo_image_surface_get_stride(surface.get());
        for(int y=0;y<f.height;++y)video_convert_row(reinterpret_cast<uint32_t*>(pixels+y*stride),f.width,nullptr,
            f.planes[0]+y*f.stride[0],f.planes[1]+(y/2)*f.stride[1],f.planes[2]+(y/2)*f.stride[2],yo,ym,rv,gu,gv,bu);
        cairo_surface_mark_dirty(surface.get());
        auto result=NativeImage::create(WTF::move(surface));if(!result)return false;
        if(next)nextImage=WTF::move(result);else {image=WTF::move(result);markFrame(f.ms);}return true;
    }
    URL address;
    ThreadSafeWeakPtr<MediaPlayer> player;
    RefPtr<PlatformMediaResourceLoader> loader;
    RefPtr<PlatformMediaResource> resource;
    Vector<uint8_t> bytes;
    BrowserAV* video=nullptr;
    BrowserAV* audio=nullptr;
    BrowserAVInfo info{};
    RefPtr<NativeImage> image,nextImage;
    PlatformTimeRanges ranges;
    AudioResampler resampler;
    Vector<int16_t> pcm;
    unsigned pcmBytes=0;
    uint32_t id=0;
    mutable unsigned lastBytes=0;
    uint64_t audioSubmitted=0;
    unsigned decoded=0,dropped=0,presented=0,delivered=0;
    double frameClock=0,framePTS=0;
    bool gathering=false;
    double position=0,base=0,clock=0,nextPTS=0,audioDecoded=0,volume=1,speed=1;
    bool playing=false,muted=false,visible=true,inViewport=true,requestPlay=false,audioEOF=false,videoEOF=false,endSignaled=false,audioOutput=false,audioUnavailable=false,audioFlushed=false;
    MediaPlayer::NetworkState network=MediaPlayer::NetworkState::Empty;
    MediaPlayer::ReadyState ready=MediaPlayer::ReadyState::HaveNothing;
    MediaPlayer::Preload preload=MediaPlayer::Preload::Auto;
};

GuestMediaClient::GuestMediaClient(GuestMedia& media):owner(media){}
void GuestMediaClient::dataReceived(PlatformMediaResource&,const SharedBuffer& data){if(RefPtr p=owner.get())p->append(data);}
void GuestMediaClient::loadFinished(PlatformMediaResource&,const NetworkLoadMetrics&){if(RefPtr p=owner.get())p->loaded();}
void GuestMediaClient::loadFailed(PlatformMediaResource&,const ResourceError&){if(RefPtr p=owner.get())p->fail(MediaPlayer::NetworkState::NetworkError);}
void GuestMediaClient::accessControlCheckFailed(PlatformMediaResource& resource,const ResourceError& error){loadFailed(resource,error);}

static bool supportedAVC(String codec){
    codec=codec.convertToASCIILowercase();
    if(codec.length()!=11||(!codec.startsWith("avc1."_s)&&!codec.startsWith("avc3."_s)))return false;
    for(unsigned i=5;i<11;++i){auto c=codec[i];if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')))return false;}
    auto profile=codec.substring(5,2);
    return profile=="42"_s||profile=="4d"_s||profile=="58"_s||profile=="64"_s;
}
class GuestMediaFactory final : public MediaPlayerFactory {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(GuestMediaFactory);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(GuestMediaFactory);
    MediaPlayerEnums::MediaEngineIdentifier identifier() const final {return MediaPlayerEnums::MediaEngineIdentifier::Wyzar;}
    Ref<MediaPlayerPrivateInterface> createMediaEnginePlayer(MediaPlayer& p) const final {return adoptRef(*new GuestMedia(p));}
    void getSupportedTypes(HashSet<String>& types) const final {
        for(auto type:{"video/mp4"_s,"audio/mp4"_s,"audio/x-m4a"_s,"audio/mpeg"_s,"audio/wav"_s,"audio/x-wav"_s})types.add(type);
    }
    MediaPlayer::SupportsType supportsTypeAndCodecs(const MediaEngineSupportParameters& parameters) const final {
        auto type=parameters.type.containerType();
        bool mp4=type=="video/mp4"_s||type=="audio/mp4"_s||type=="audio/x-m4a"_s;
        bool supported=mp4||type=="audio/mpeg"_s||type=="audio/wav"_s||type=="audio/x-wav"_s;
        if(!supported)return MediaPlayer::SupportsType::IsNotSupported;
        for(const auto& codec:parameters.type.codecs()){
            if(mp4){if(!supportedAVC(codec)&&codec!="mp4a.40.2"_s)return MediaPlayer::SupportsType::IsNotSupported;}
            else if(codec!="mp3"_s&&codec!="1"_s)return MediaPlayer::SupportsType::IsNotSupported;
        }
        return parameters.type.codecs().isEmpty()?MediaPlayer::SupportsType::MayBeSupported:MediaPlayer::SupportsType::IsSupported;
    }
};
void wyzarRegisterMediaEngine(MediaEngineRegistrar add){add(makeUnique<GuestMediaFactory>());}
}
extern "C" void wyzarMediaTick(){
    Vector<RefPtr<WebCore::GuestMedia>> retained;
    for(auto* media:WebCore::players)retained.append(media);
    for(auto& media:retained)media->tick();
}
// A paused frame, including the last frame, still participates in paint.
extern "C" bool wyzarVisibleVideo(){
    for(auto* media:WebCore::players)if(media->visibleVideo())return true;
    return false;
}
extern "C" bool wyzarMediaNeedsTick(){for(auto* media:WebCore::players)if(media->needsTick())return true;return false;}
#endif
