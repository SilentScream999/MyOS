// Included by the native FFmpeg H.264 decoder after its internal types.
#include "avc_state.h"
static int wyz_try_picture(H264Context* h,const H2645NAL* nal){
    WyzAvcState* state=h->avctx->opaque;
    if(!state || state->failure)return 0;
    const SPS* s=h->ps.sps;
    const PPS* p=h->ps.pps;
    H264SliceContext* sl=h->slice_ctx;
    int pred=nal->type==H264_NAL_SLICE;
    uint64_t previous=state->token;
    state->token=0;
    if(!s||!p||!h->cur_pic_ptr||!h->cur_pic_ptr->f||!h->is_avc||h->current_slice!=1||
       h->nb_slice_ctx_queued!=1||sl->first_mb_addr||!nal->ref_idc||
       (s->profile_idc!=66&&s->profile_idc!=77&&s->profile_idc!=100)||
       s->chroma_format_idc!=1||s->bit_depth_luma!=8||s->bit_depth_chroma!=8||s->transform_bypass||
       !s->frame_mbs_only_flag||s->poc_type!=2||s->ref_frame_count!=1||
       s->scaling_matrix_present||p->pic_scaling_matrix_present_flag||
       p->slice_group_count!=1||p->weighted_pred||
       p->redundant_pic_cnt_present||!p->deblocking_filter_parameters_present||
       p->chroma_qp_index_offset[0]!=p->chroma_qp_index_offset[1]||
       sl->deblocking_filter>1||nal->raw_size<2||nal->raw_size>WYZ_AVC_MAX||
       sl->slice_type!=(pred?AV_PICTURE_TYPE_P:AV_PICTURE_TYPE_I)||
       (pred&&(!previous||sl->ref_count[0]!=1||sl->ref_list[0][0].parent!=state->reference)))return 0;
    for(int i=0;i<h->pkt.nb_nals;i++){
        const H2645NAL* other=&h->pkt.nals[i];
        if(other!=nal&&other->type>=1&&other->type<=5)return 0;
    }
    int bits=get_bits_count(&sl->gb);
    // CABAC starts after the alignment one bits of the slice header.
    if(p->cabac)bits=(bits+7)&~7;
    // Long-format offsets count the original escaped NAL. Decline headers
    // containing a prevention byte rather than misaddress the payload.
    if(bits<8||bits>=nal->raw_size*8||bits>nal->size*8||
       memcmp(nal->data,nal->raw_data,(bits+7)/8))return 0;
    WyzAvc j={
        .nal=(uintptr_t)nal->raw_data,.pixels=(uintptr_t)state->pixels,.previous=pred?previous:0,
        .width=h->mb_width*16,.height=h->mb_height*16,.length=nal->raw_size,.bits=bits,
        .number=sl->frame_num,.log2_frame=s->log2_max_frame_num,.qp=sl->qscale,.init_qp=p->init_qp,
        .chroma=p->chroma_qp_index_offset[0],.alpha=sl->slice_alpha_c0_offset/2,
        .beta=sl->slice_beta_offset/2,.filter=sl->deblocking_filter,
        .constrained=p->constrained_intra_pred,.direct=s->direct_8x8_inference_flag,.predicted=pred,
        .cabac=p->cabac,.cabac_init=p->cabac&&pred?sl->cabac_init_idc:0,.transform8=p->transform_8x8_mode
    };
    if(j.width>1920||j.height>1088)return 0;
    // A changed parameter set must earn its own IDR and P comparisons.
    unsigned coding=j.cabac|(j.transform8<<1);
    if(state->coding!=coding||state->width!=j.width||state->height!=j.height){
        if(pred)return 0;
        state->coding=coding;state->width=j.width;state->height=j.height;
        state->verified=0;
    }
    AVFrame* f=h->cur_pic_ptr->f;
    AVBufferRef* surface=NULL;
    if(state->direct&&state->verified==3&&!f->opaque_ref&&!s->crop_left&&!s->crop_top&&
       s->crop_right<16&&s->crop_bottom<16){
        surface=wyz_surface_new(j.width,j.height);
        if(surface)j.pixels=0;
    }
    int64_t token=state->submit(&j);
    if(surface&&token<=0){
        av_buffer_unref(&surface);
        if(token==-8||token==-1){
            state->direct=0;j.pixels=(uintptr_t)state->pixels;
            token=state->submit(&j);
        }
    }
    if(token<=0){state->failure=token?token:-1;return 0;}
    state->token=token;state->reference=h->cur_pic_ptr;
    unsigned flag=1u<<pred;
    int compare=!(state->verified&flag);
    if(compare&&ff_h264_execute_decode_slices(h)<0){state->failure=-6;return -1;}
    if(surface){
        ((WyzSurface*)surface->data)->token=token;
        f->opaque_ref=surface;
    }else for(unsigned plane=0;plane<3;++plane){
        unsigned w=plane?j.width/2:j.width,rows=plane?j.height/2:j.height;
        const uint8_t* src=state->pixels+(plane?j.width*j.height+plane-1:0);
        for(unsigned y=0;y<rows;++y,src+=j.width){
            uint8_t* dst=f->data[plane]+y*f->linesize[plane];
            if(!compare&&!plane){memcpy(dst,src,w);continue;}
            if(!compare){
                // Split interleaved UV without a branch for every sample.
                for(unsigned x=0;x<w;++x)dst[x]=src[2*x];
                continue;
            }
            for(unsigned x=0;x<w;++x){
                uint8_t v=src[plane?2*x:x];
                if(dst[x]!=v){state->failure=-7;return 1;}
            }
        }
    }
    state->verified|=flag;
    if(compare)return 1;
    ++state->used;
    sl->mb_y=h->mb_y=h->mb_height;
    h->nb_slice_ctx_queued=0;
    return 2;
}

static int wyz_picture(H264Context* h,const H2645NAL* nal){
    int result=wyz_try_picture(h,nal);
    if(result||!h->avctx->opaque)return result;
    // A declined slice, timeout or lag fallback may need a GPU-only reference.
    // Hydrate the actual DPB buffers before FFmpeg runs motion compensation.
    for(int i=0;i<H264_MAX_PICTURE_COUNT;++i){
        H264Picture* pic=&h->DPB[i];
        AVFrame* f=pic->f;
        if(!pic->reference||!f||!f->opaque_ref)continue;
        WyzSurface* s=(WyzSurface*)f->opaque_ref->data;
        if(wyz_surface_read(s,f->data,f->linesize,s->w,s->h)<0)return -1;
        av_buffer_unref(&f->opaque_ref);
    }
    return 0;
}
