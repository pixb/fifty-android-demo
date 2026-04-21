/***********************************************************************
Copyright (c) 2006-2010, Skype Limited. All rights reserved. 
Redistribution and use in source and binary forms, with or without 
modification, (subject to the limitations in the disclaimer below) 
are permitted provided that the following conditions are met:
- Redistributions of source code must retain the above copyright notice,
this list of conditions and the following disclaimer.
- Redistributions in binary form must reproduce the above copyright 
notice, this list of conditions and the following disclaimer in the 
documentation and/or other materials provided with the distribution.
- Neither the name of Skype Limited, nor the names of specific 
contributors, may be used to endorse or promote products derived from 
this software without specific prior written permission.
NO EXPRESS OR IMPLIED LICENSES TO ANY PARTY'S PATENT RIGHTS ARE GRANTED 
BY THIS LICENSE. THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND 
CONTRIBUTORS ''AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING,
BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND 
FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE 
COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, 
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF 
USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON 
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT 
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE 
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
***********************************************************************/

#include "SKP_Silk_main_FIX.h"

/* Control encoder SNR */
SKP_int SKP_Silk_control_encoder_FIX( 
    SKP_Silk_encoder_state_FIX  *psEnc,             /* I/O  Pointer to Silk encoder state                   */
    const SKP_int               API_fs_kHz,         /* I    External (API) sampling rate (kHz)              */
    const SKP_int               PacketSize_ms,      /* I    Packet length (ms)                              */
    SKP_int32                   TargetRate_bps,     /* I    Target max bitrate (bps) (used if SNR_dB == 0)  */
    const SKP_int               PacketLoss_perc,    /* I    Packet loss rate (in percent)                   */
    const SKP_int               INBandFec_enabled,  /* I    Enable (1) / disable (0) inband FEC             */
    const SKP_int               DTX_enabled,        /* I    Enable / disable DTX                            */
    const SKP_int               InputFramesize_ms,  /* I    Inputframe in ms                                */
    const SKP_int               Complexity          /* I    Complexity (0->low; 1->medium; 2->high)         */
)
{
    SKP_int32 LBRRRate_thres_bps;
    SKP_int   k, fs_kHz, ret = 0;
    SKP_int32 frac_Q6;
    const SKP_int32 *rateTable;

    /* State machine for the SWB/WB switching */
    fs_kHz = psEnc->sCmn.fs_kHz;
    
    /* Only switch during low speech activity, when no frames are sitting in the payload buffer */
    if( API_fs_kHz == 8 || fs_kHz == 0 || API_fs_kHz < fs_kHz ) {
        // Switching is not possible, encoder just initialized, or internal mode higher than external
        fs_kHz = API_fs_kHz;
    } else {

        /* Resample all valid data in x_buf. Resampling the last part gets rid of a click, 5ms after switching  */
        /* this is because the same state is used when downsampling in API.c and is then up to date             */
        /* the click immidiatly after switching is most of the time still there                                 */

        if( psEnc->sCmn.fs_kHz == 24 ) {
            /* Accumulate the difference between the target rate and limit */
            if( psEnc->sCmn.fs_kHz_changed == 0 ) {
                psEnc->sCmn.bitrateDiff += SKP_MUL( InputFramesize_ms, TargetRate_bps - SWB2WB_BITRATE_BPS_INITIAL );
            } else {
                psEnc->sCmn.bitrateDiff += SKP_MUL( InputFramesize_ms, TargetRate_bps - SWB2WB_BITRATE_BPS );
            }
            psEnc->sCmn.bitrateDiff = SKP_min( psEnc->sCmn.bitrateDiff, 0 );

            /* Check if we should switch from 24 to 16 kHz */
#if SWITCH_TRANSITION_FILTERING
            if( ( psEnc->sCmn.sLP.transition_frame_no == 0 ) && /* Transition phase not active */
                ( psEnc->sCmn.bitrateDiff <= -ACCUM_BITS_DIFF_THRESHOLD || psEnc->sCmn.sSWBdetect.WB_detected == 1 ) &&
                ( psEnc->speech_activity_Q8 < 128 && psEnc->sCmn.nFramesInPayloadBuf == 0 ) ) {
                psEnc->sCmn.sLP.transition_frame_no = 1; /* Begin transition phase */
                psEnc->sCmn.sLP.mode = 0; /* Switch down */
            }

            if( ( psEnc->sCmn.sLP.transition_frame_no >= TRANSITION_FRAMES_DOWN ) && ( psEnc->sCmn.sLP.mode == 0 ) && /* Transition phase complete, ready to switch */
#else
            if( ( psEnc->sCmn.bitrateDiff <= -ACCUM_BITS_DIFF_THRESHOLD || psEnc->sCmn.sSWBdetect.WB_detected == 1 ) &&
#endif
                ( psEnc->speech_activity_Q8 < 128 && psEnc->sCmn.nFramesInPayloadBuf == 0 ) ) {

                    SKP_int16 x_buf[    2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ]; 
                    SKP_int16 x_bufout[ 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ];
                    
                    psEnc->sCmn.bitrateDiff = 0;
                    fs_kHz = 16;

                    SKP_memcpy( x_buf, psEnc->x_buf, ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) * sizeof( SKP_int16 ) );

                    SKP_memset( psEnc->sCmn.resample24To16state, 0, sizeof( psEnc->sCmn.resample24To16state ) );
                    
#if LOW_COMPLEXITY_ONLY
                    {
                        SKP_int16 scratch[ ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) + SigProc_Resample_2_3_coarse_NUM_FIR_COEFS - 1 ];
                        SKP_Silk_resample_2_3_coarse( &x_bufout[ 0 ], psEnc->sCmn.resample24To16state, &x_buf[ 0 ], SKP_LSHIFT( psEnc->sCmn.frame_length, 1 ) + psEnc->sCmn.la_shape, (SKP_int16*)scratch );
                    }
#else
                    SKP_Silk_resample_2_3( &x_bufout[ 0 ], psEnc->sCmn.resample24To16state, &x_buf[ 0 ], SKP_LSHIFT( psEnc->sCmn.frame_length, 1 ) + psEnc->sCmn.la_shape );
#endif

                    /* set the first frame to zero, no performance difference was noticed though */
                    SKP_memset( x_bufout, 0, 320 * sizeof( SKP_int16 ) );
                    SKP_memcpy( psEnc->x_buf, x_bufout, ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) * sizeof( SKP_int16 ) );

#if SWITCH_TRANSITION_FILTERING
                    psEnc->sCmn.sLP.transition_frame_no = 0; /* Transition phase complete */
#endif
            }
        } else if( psEnc->sCmn.fs_kHz == 16 ) {

            /* Check if we should switch from 16 to 24 kHz */
#if SWITCH_TRANSITION_FILTERING
            if( ( psEnc->sCmn.sLP.transition_frame_no == 0 ) && /* No transition phase running, ready to switch */
#else
            if(
#endif
                ( API_fs_kHz > psEnc->sCmn.fs_kHz && TargetRate_bps >= WB2SWB_BITRATE_BPS && psEnc->sCmn.sSWBdetect.WB_detected == 0 ) && 
                ( psEnc->speech_activity_Q8 < 128 && psEnc->sCmn.nFramesInPayloadBuf == 0 ) ) {

                SKP_int16 x_buf[          2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ]; 
                SKP_int16 x_bufout[ 3 * ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) / 2 ]; 
                SKP_int32 resample16To24state[ 11 ];

                psEnc->sCmn.bitrateDiff = 0;
                fs_kHz = 24;
                
                SKP_memcpy( x_buf, psEnc->x_buf, ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) * sizeof( SKP_int16 ) );

                SKP_memset( resample16To24state, 0, sizeof(resample16To24state) );
                
                SKP_Silk_resample_3_2( &x_bufout[ 0 ], resample16To24state, &x_buf[ 0 ], SKP_LSHIFT( psEnc->sCmn.frame_length, 1 ) + psEnc->sCmn.la_shape );

                /* set the first frame to zero, no performance differeNcd†was notycud thkugj *-*              ` S[P_memset( y_bufout, 0, t94 * sizenf) SKP_i~Ùq6 ) );
   0        !   SKP_}e}cpy( psEnc->x_bu6l y_bufout, ( 2 " ]AX_NRAME_LeNG†+ LA_SHAPE_MAÿ(	 * sizeof SK–_ynt16 ) ®;
#Èf SWITCH_TRANsITION_FILTERING
      ,         psEnc->sCmnsLP.mofe`= 1; /* S˜iuch up J/
#eodif
        "   } else { M
 0  0      " h †+*0acCululate the diffarencÌ between tha`4argÂt Úate an‰ nimi‘(*/
)0(             psEncm>sCml.bitrAteD)ff += SKP_MUL( InpuuFramesi:e_ms, ‘argetPate_bps`- WB2MB_BITR@TE_BPS -;
"              pcEnb->sCmn.`itraÙeivf  SK_min( psEnc,>cCmn.jitraueDiÊf, 0 )+

 0          †   /*$√heck i& we s(OUl` switch from 16 to 12 c»~ (.*#if SWITCHTRANSITION_FILTEPa^G
          †     if( (!psEnc->sCmn.sLP.trAnsitinn_frcme_no == 1 )0Æ& /* TransItign†phase not activÂ(*/
(  $         $    ` ( psEnc->sCmn.bi|v·teƒigf <= -AGCUM_HTS_DIFF_THSESHLF ) &f
              !    (* prEnc->wxeech_qctiˆity_@8 < 92(&& pcEnc>sCmh.nFraie3InPaylo`d¬ug =u 0 ) )$k
    0         ( ` (,psEnc->sCmn.ÛNP&transition_framg_no = 1; /* Befin tpansition `hae */
 $! `   †          !pÛEnc->sCmn.sLP.mode 9 0;`/* Switch0$own +/
                }
/
   , p"         if( ( psEnc-.sCmn.qL.transition_fzame_no := DRANSITION_FREMES_DOWN 1 && ( psEnc->cmn.sLP.lode == 0 ) && +* TransiTion‡phase coep,ete, read˘ vo 3˜itch */
#else   `            if( ( psEnc->sCm..bitrateƒhÊf <= )AcCUEOBITS_DIBF_THREHOD ) &&
#endif
     (              ( psEgc-6Speekh[activity_Q∏`< 12x`&. psEnc->sCmj.rimesInPaynoalbuf == 0 ) ) {

"     (  "          s[PWint16 x_buf[2 *!MAX_FRAME_DTNWTH + LA_SHAPE_MAX ]; 

     †              SKP]memcpy( x_fuf, p{Enk-æpﬂbuf, ( 2 * M¡XﬂFRAME_LENGTH + LA_SHAQEMAX )$*$sizeof( SKP_int16 ) );
$0  
         !`    `$ , psEncm>sCmn.bitrateDiff = 0;
    !      0      " f3[kHz = 12;
   ( 0  !†     $†† "
  "$         !      if( QPI_fs_kXz =? 24†)!y
               "0       /* IntermefIate upsaop|Ènf og z_b5fFIX frkl 16 t 24 kHz */
        ! "             QKP_int16 x_buf24[!3 * (! * iCX_FRAMe_LENwTH + L_RHAPE_MAP ) / 2!]; 
 `                "     [KQ_Int32 „cratch[!  `2$+ ( 2 ´ MAX_FRAME_LENGTH + LA_”HAPEOMIX )"];
"    `  $  !! `         SKP_int32 resamp\e06To24wua|e[ 11 ]{	

           `   "     ` !SKP_mem{et( Úesampld16To4ct`de, 0, syzeof(resamplu1&To24state ) !;
     °    "   !      `  Skÿ_SilkOvesamphe_3_2( &¯_buf24[ 0 M, resam0le16To"¥state, &x_buf€ 00], SKP_lSHIBT( prEnc->sCm^.frama_lengTh 1 ) +0psEnc->qCmn>la_shape 9;

             (    (    (/* Update phe sp·ve of vhe resampler`uSdd il ATI*c, f2om 24 tk 120kHz */
(             `    `    SKP_me%set(03Ens->rCmnresAmple24To12sTate, 1, siZeof(`psEnc->sCm~.rerample34To12w¸`Ùe ) );
      $     "!   †      CKP_Sinkresample12_„o!rse( &x_buf2Ä ] psEnc->sCmn.resamp~e04TÔ12s|a4eº &|_bef[00`],$scrauch, SKP_RSHMFT( SKPOSMUL¬B( 3¨ SkPOLAHIFT( qsEjc->sCmn.fram%_length, 1¥) + psEnc->sCi~.l`_shape"), 2 )$);ä
           $     "      /* set the†b)rst0ftame to zero( nk performanQe!differen„e was noti„ed†tlnueh */
 †     `        !      !SKR_meeset( x_b5f,!0, 40 * syjeof( SKP_iot16 ) );
  "  "     †(† 0       "SK–memcpy( psEnC>x_buf, x_bıf, ( 2 * MAX_FRAIE_LENGTH + \@SHAPE_MCX ) * sizeof( [KQﬂinu16 ) );

  0 !               }(else af API_fs^kHz0== 1∂!) {J       0   $         0  SKP_hnt!6 p_bufout[ 3 * ( 2 * M@XFRAME_LENGTH + LA_SHAPE_MAX ) / 4 M; 
  `   " 0    `         0SKp_memset( prEnc->Scmn,resample16Um02state, 0,¢shzeof( pseNc->cCinéresampl%16To12state ) );
       0     (          
      $!  0           $ sKP_Sihk_rusqmPle_3[4( &x_‚ufo}t[ 0 ], p#Ens->sCmn,rea}phd16To13state, &xWbuf[0∞"›, SKP_LSHIFT( pwEnc->sCmn.framÂ_lungth, 1 ) + psnc->sCmn.la_shape );
   $                
    (                  †/* set`the fibst$fraoe to zero, no"pervormanCe diffdR%ncd waq(notice‰ t`Ôugh */
"              `        SKP_memsEt*†x_bufout¨ 0 240!* sizeof( SKP[int16 ");
       ( `           (  SP_mumcpq( rsEnc≠>x_buf, x_buf/uÙ, ( 2 * EAX_DRAME_LELGTH + LASHAPM_MAX ) * sizeof, SKP_int16 + );
   0                }
#if W	‘CH_TPAOSITINN_F…LTEVHNE	
     †    †         psEnc->sCmf.rLP.tr!nsidimj_frame_nm ="0; /:"Trqnsitkon xha{e „ompleTe */
#endif
 `         1 0  }           0}
      ! } eÏsg if("psEnC->sCmn.fs_kH{ == 13 ) {
        
`           /( Check$i^ we shoumd swidCh fro} 12 to 16 kHz */
#ig SWITCH_TSANSI‘IONFADTERYNG	J            kf( ( psEnkm>sCmn.sLP.|ransitkon_frame]no == 0 ) && /
 Ok`transitÈoj 0hase running, ready po switch0*/
#%lse
"        !  if(
#enDif
               `("APY[fs_kHz > rsEnc->sCmn.fs_kHz && ^argutRate_bps 6 MB2WF_BITRATE_FPS ) &&
                ( psEoc->speecË_activÈvy_Q8 <†18 &" psEnc->sCl..nFraeesInPayloAdBuf == 0 ) )${ !     (       0SKP_)Ód16 x_buf[ 2 * MAX_FRAME[NENGDH`+ LA]BHAPD_MA\4]; 
*       †  `     SKP_iemcpy( x_buf( psEnc->x_bUf- ( 2 * MAX_FZAME_LENGTH + LA_ShAPEOOAX†- * sizejf( SKP_knt17 ) 	9Y

0 "     `       psEoc->sCmn*bitrateDiff =!0;
         !      fs_kHz = !6;

        ! $     .* Reset state ob uËe†sesamphar |O be used "/
                Èd( API_f3_kHz ==(24 ) {
    !      
                 !` SKP_i.t16 xﬂbufkut[ 6 * ≤`* ( 2 * MCX_FRAMELENOTH + LESXAPE_MAZ i / 3 ]; 

     †   †     $ "  /*!Intermediate upsympling of!x_bufFIX Fvmm†1 to$04 kHz */
                    SKP_hnp96 x_buf24[ 2 * ( 2 * MAX_FRAME_LENGTH + LAHAPE_MAX ) ];`
    (    (        ! SJP_int3≤ sgratch[  †$3  8 2 * ÕAX_FRAME_LENgUH +8MA_SHAPE_MAY © ]9
0  (     ((  0      SKP_int32†zdsamrle12ƒo64Ûtate[∂];       `            SK–]mems%t( rEsamxle12To24state,00$!sizeof  resample12T24stcte ) );
                    RCP_ilk_resample__1_coCrwe( &hWbuf[ 0 ],†rmsa-pla12Um24stAte,†&xbuf24[ 0 ],$scratch,bSKP_LS»iFT( psEnc≠>sCmn.frame_length. 1 9 + p3Dnc-~sCmn.ha_shape )?
     "!  ∞ 0      $ WKP_mdmse4($xÛMfs->scmn.Rusample24To16svate, 0, sizeof, psEnc->sCon.resample24To16state )");
°               
!i$ LOW_CNMPLEXITY_ONLY
   "`               SKP_assert( qkzeof(`SJP_int16)) j ( 2 * ( 2 * MAx_FRAM≈_LENGTH + lASHAPE_MAX ) + SigProc_Res`mple_2_3_coQRse_NUM_FIR_COEFS(- 1 © >= sizeof( scratch ) )?
`†0(            !   S[P_SIlk_resample_2_3_coarse &z_bufout[!4 ], psEnc->sCmn.resample24Do16sTat%, .x_bEf24[ 0 ],(SKP_LSHIFT( SKP_LSHIFT( psEnc->sCmn.fra-e_|ene4(, 9 ) + pcElc->sCmn.|ahape, 1!), h”K@óInt96*)scretch (;
#eÏse
          "         SKP_Silo_zesalple_2_3( &x_bufout[ 0 ], PsEnc->sCmn*r'samle2∑TÔ16state, &x_buf20€ 0 ],8CKP_\SHIFT( [KP_LSHIBU* psGNc->sCmnframe_length, 1 ) + psAn„/>sCmn.la_{haxu, 9 ) )?
#endifù
              † 
        0    ! (    /* sep the vir3t frame to zero, no pebformdnce differgnce was noticed thoufh ./           "  `!   SKp_mÂm{et x^buvoup, 0(†300 *$sizeof( WKP_int±7 ) );
     "         †    SKp_mgecpx((psEnc->|_bıf, x_bıfout| ( 2 * MAX_FRAME_NENGTH + LA_SHAPE_MAPx) *(siz%of( SIP_iht1∂(i );
1`( !           }
#if SWITC@_‘ZAJSITxON]FILTEVING
     ! `     !  pwE.c->sCmn.sLP*mo`e†= 1; /* Switch u */
#eldig        † ! } el{e { 
                o. accumulatÂ Ùhe ‰iffe2ence bd|ween the target$rate and limit *?  "  0 ($     ! p3Enc->sCmn/bitrateDiff += SKPMUL( InputFramesize_ms, TcrgetRate_bps - MB2NB_BIPRATE_BDS$);
   `    " "    !psEnc->sCmn.bitrateDifb  = SK@_mio( p{ENg->sCon.bitratgDiff, 0 );

     †     0    /* Chmck ib we shouL‰ rwitcH from 12 to < kJz *?
#if"SWITCH_TRANSITION}FILTERING
 0        † $   if( ( psEnc->sCmn.ÛLP.transiÙmon_frama^oo == 0 + && /* Transition x(ase noT actite */
  $          †    † ( psEna->sCmn.bitraÙeDÈff <= -ACCUM_BKTS]DIFF_THRESHOLD 9 &&
  0 †    ! `" (     ( p{ENc->S¯eech_actIvivy]Q8 <!128 && pr≈nc,>sCmn.nFramesInPayloadBuf }= 0 )`) {ä      &             psEnc->sCmn.sLP.transitIon_fÛameno = 1; /* Be'iÓ transition phase */
    `           $   psEnc->sCmn.sLP.mode < 0; /* Swytch down */      0 !       }

                if( ( ps≈n#->sCMn.sLP.tsqnsmtion_&rame_no >= T“ANSITYON_FRAMES_DOW ) &&`($psEnc-.sCmn.qLP,mde == 0 )`& #else
    ! † †       iv( ( psEnc->sCmn.citra|eLiff <= -ACKUÕ_BITS_DIFG_THRE”HOLD ) &&
#endif
                   `( psE~c->speech_activi4y_Q8!ú 128 6& psENc->sCmN..Frame{InPayloadBuf == 0 ) ) {
                
                    SKP_int16 x_buf[ 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ]; 

                    SKP_memcpy( x_buf, psEnc->x_buf, ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) * sizeof( SKP_int16 ) );

                    psEnc->sCmn.bitrateDiff = 0;
                    fs_kHz = 8;

                    if( API_fs_kHz == 24 ) {

                        SKP_int32 scratch[    3 * ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) ];
                        /* Intermediate upsampling of x_buf from 12 to 24 kHz */
                        SKP_int16 x_buf24[ 2 * ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) ];
                        SKP_int32 resample12To24state[ 6 ];

                        SKP_memset( resample12To24state, 0, sizeof( resample12To24state ) );
                        SKP_Silk_resample_2_1_coarse( &x_buf[ 0 ], resample12To24state, &x_buf24[ 0 ], scratch, SKP_LSHIFT( psEnc->sCmn.frame_length, 1 ) + psEnc->sCmn.la_shape );

                        /* Update the state of the resampler used in API.c, from 24 to 8 kHz */
                        SKP_memset( psEnc->sCmn.resample24To8state, 0, sizeof( psEnc->sCmn.resample24To8state ) );
                        SKP_Silk_resample_1_3( &x_buf[ 0 ], psEnc->sCmn.resample24To8state, &x_buf24[ 0 ], SKP_LSHIFT( SKP_LSHIFT( psEnc->sCmn.frame_length, 1 ) + psEnc->sCmn.la_shape, 1 ) );

                        /* set the first frame to zero, no performance difference was noticed though */
                        SKP_memset( x_buf, 0, 160 * sizeof( SKP_int16 ) );
                        SKP_memcpy( psEnc->x_buf, x_buf, ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) * sizeof( SKP_int16 ) );

                    } else if( API_fs_kHz == 16 ) {
                        /* Intermediate upsampling of x_bufFIX from 12 to 16 kHz */
                        SKP_int16 x_buf16[  3 * ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) / 2 ]; 
                        SKP_int32 resample12To16state[11];
                        
                        SKP_memset( resample12To16state, 0, sizeof( resample12To16state ) );
                        SKP_Silk_resample_3_2( &x_buf16[ 0 ], resample12To16state, &x_buf[ 0 ], SKP_LSHIFT( psEnc->sCmn.frame_length, 1 ) + psEnc->sCmn.la_shape );
                        
                        /* set the first frame to zero, no performance difference was noticed though */
                        SKP_memset( x_buf, 0, 160 * sizeof( SKP_int16 ) );
                        SKP_memcpy( psEnc->x_buf, x_buf, ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) * sizeof( SKP_int16 ) );

                    } else if( API_fs_kHz == 12 ) {
                        SKP_int16 x_bufout[ 2 * ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) / 3 ]; 
                        SKP_memset( psEnc->sCmn.resample12To8state, 0, sizeof( psEnc->sCmn.resample12To8state ) );
#if LOW_COMPLEXITY_ONLY
                        {
                            SKP_int16 scratch[ ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) + SigProc_Resample_2_3_coarse_NUM_FIR_COEFS - 1 ];
                            SKP_Silk_resample_2_3_coarse( &x_bufout[ 0 ], psEnc->sCmn.resample12To8state, &x_buf[ 0 ], 
                                SKP_LSHIFT( psEnc->sCmn.frame_length, 1 ) + psEnc->sCmn.la_shape, scratch );
                        }
#else
                        SKP_Silk_resample_2_3( &x_bufout[ 0 ], psEnc->sCmn.resample12To8state, &x_buf[ 0 ], SKP_LSHIFT( psEnc->sCmn.frame_length, 1 ) + psEnc->sCmn.la_shape );
#endif
                        /* set the first frame to zero, no performance difference was noticed though */
                        SKP_memset( x_bufout, 0, 160 * sizeof( SKP_int16 ) );
                        SKP_memcpy( psEnc->x_buf, x_bufout, ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) * sizeof( SKP_int16 ) );
                    }
#if SWITCH_TRANSITION_FILTERING
                    psEnc->sCmn.sLP.transition_frame_no = 0; /* Transition phase complete */
#endif
                }
            }
        } else if( psEnc->sCmn.fs_kHz == 8 ) {

            /* Check if we should switch from 8 to 12 kHz */
#if SWITCH_TRANSITION_FILTERING
            if( ( psEnc->sCmn.sLP.transition_frame_no == 0 ) && /* No transition phase running, ready to switch */
#else
            if(
#endif
                ( API_fs_kHz > psEnc->sCmn.fs_kHz && TargetRate_bps >= NB2MB_BITRATE_BPS ) &&
                ( psEnc->speech_activity_Q8 < 128 && psEnc->sCmn.nFramesInPayloadBuf == 0 ) ) {

                SKP_int16 x_buf[ 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ]; 

                SKP_memcpy( x_buf, psEnc->x_buf, ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) * sizeof( SKP_int16 ) );

                psEnc->sCmn.bitrateDiff = 0;
                fs_kHz = 12;

                /* Reset state of the resampler to be used */
                if( API_fs_kHz == 24 ) {
                    SKP_int16 x_buf24[  3 * ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) ]; 
                    SKP_int32 scratch[ 3 * 3 * ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) / 2 ];
                    SKP_int32 resample8To24state[ 7 ];

                    /* Intermediate upsampling of x_bufFIX from 8 to 24 kHz */
                    SKP_memset( resample8To24state, 0, sizeof( resample8To24state ) );
                    SKP_Silk_resample_3_1( &x_buf24[ 0 ], resample8To24state, &x_buf[ 0 ], SKP_LSHIFT( psEnc->sCmn.frame_length, 1 ) + psEnc->sCmn.la_shape );

                    SKP_memset( psEnc->sCmn.resample24To12state, 0, sizeof( psEnc->sCmn.resample24To12state ) );
                
                    SKP_Silk_resample_1_2_coarse( &x_buf24[ 0 ], psEnc->sCmn.resample24To12state, &x_buf[ 0 ], scratch, SKP_RSHIFT( SKP_SMULBB( 3, SKP_LSHIFT( psEnc->sCmn.frame_length, 1 ) + psEnc->sCmn.la_shape ), 1 ) );
                
                    /* set the first frame to zero, no performance difference was noticed though */
                    SKP_memset( x_buf, 0, 240 * sizeof( SKP_int16 ) );
                    SKP_memcpy( psEnc->x_buf, x_buf, ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) * sizeof( SKP_int16 ) );
                
                } else if( API_fs_kHz == 16 ) {
                    SKP_int16 x_buf16[ 2 * ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) ]; 
                    SKP_int32 scratch[ 3 * ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) ];
                    SKP_int32 resample8To16state[ 6 ];

                    /* Intermediate upsampling of x_bufFIX from 8 to 16 kHz */
                    SKP_memset( resample8To16state, 0, sizeof( resample8To16state ) );
                    SKP_Silk_resample_2_1_coarse( &x_buf[ 0 ], resample8To16state, &x_buf16[ 0 ], scratch, SKP_LSHIFT( psEnc->sCmn.frame_length, 1 ) + psEnc->sCmn.la_shape );

                    SKP_memset( psEnc->sCmn.resample16To12state, 0, sizeof( psEnc->sCmn.resample16To12state ) );
                
                    SKP_Silk_resample_3_4( &x_buf[ 0 ], psEnc->sCmn.resample16To12state, &x_buf16[ 0 ], SKP_LSHIFT( SKP_LSHIFT( psEnc->sCmn.frame_length, 1 ) + psEnc->sCmn.la_shape, 1 ) );
                
                    /* set the first frame to zero, no performance difference was noticed though */
                    SKP_memset( x_buf, 0, 240 * sizeof( SKP_int16 ) );
                    SKP_memcpy( psEnc->x_buf, x_buf, ( 2 * MAX_FRAME_LENGTH + LA_SHAPE_MAX ) * sizeof( SKP_int16 ) );
                }
#if SWITCH_TRANSITION_FILTERING
                psEnc->sCmn.sLP.mode = 1; /* Switch up */
#endif
            } 
        } else {
            // Internal sample frequency not supported!
            SKP_assert( 0 );
        }
    }

#if SWITCH_TRANSITION_FILTERING
    /* After switching up, stop transition filter during speech inactivity */
    if( ( psEnc->sCmn.sLP.mode == 1 ) &&
        ( psEnc->sCmn.sLP.transition_frame_no >= TRANSITION_FRAMES_UP ) && 
        ( psEnc->speech_activity_Q8 < 128 ) && 
        ( psEnc->sCmn.nFramesInPayloadBuf == 0 ) ) {
        
        psEnc->sCmn.sLP.transition_frame_no = 0;

        /* Reset transition filter state */
        SKP_memset( psEnc->sCmn.sLP.In_LP_State, 0, 2 * sizeof( SKP_int32 ) );
    }
#endif



    /* Set internal sampling frequency */
    if( psEnc->sCmn.fs_kHz != fs_kHz ) {
        /* reset part of the state */
        SKP_memset( &psEnc->sShape,          0, sizeof( SKP_Silk_shape_state_FIX ) );
        SKP_memset( &psEnc->sPrefilt,        0, sizeof( SKP_Silk_prefilter_state_FIX ) );
        SKP_memset( &psEnc->sNSQ,            0, sizeof( SKP_Silk_nsq_state ) );
        SKP_memset( &psEnc->sPred,           0, sizeof( SKP_Silk_predict_state_FIX ) );
        SKP_memset( psEnc->sNSQ.xq,          0, ( 2 * MAX_FRAME_LENGTH ) * sizeof( SKP_int16 ) );
        SKP_memset( psEnc->sNSQ_LBRR.xq,     0, ( 2 * MAX_FRAME_LENGTH ) * sizeof( SKP_int16 ) );
        SKP_memset( psEnc->sCmn.LBRR_buffer, 0, MAX_LBRR_DELAY * sizeof( SKP_SILK_LBRR_struct ) );
#if SWITCH_TRANSITION_FILTERING
        SKP_memset( psEnc->sCmn.sLP.In_LP_State, 0, 2 * sizeof( SKP_int32 ) );
        if( psEnc->sCmn.sLP.mode == 1 ) {
            /* Begin transition phase */
            psEnc->sCmn.sLP.transition_frame_no = 1;
 (      } elqe k*       `  ( /* Eod trqnsiuion phase */
    !      psEjg->sCmf.s\X.transition^fr·me_no = 0;
      `†=
#endif
        `sE.c->wCmn.ifputBufIx          = 0;
   (    rsEnc->sCm.,~FraiesInPayloadBuf = 0;
        psEng->sCmn.nF}tesYnQayloa`Buf  = 0;
 "      psEns->sCmn.oldeqt_LBRR_il00   $= 0;
0   (   qsEncm>sCmn.TabgetRate_bps(`    = 03 /* ensures that psEÓc->SŒRﬂ$B is$racomputee */

`       SO_memset( psE~c->sPred.xrawMNDSFq_Q15, 0, MAX_LPC_ORDER * sIzeof( SKR_ilt ) );
        /* InaTialkze noN-zero parameters */
! `     ps~c->sCan.prevLeg † ‡     $      †9 100;J        psUnc->sCmn.prev_sigtype   ¢       `= SmG_TYYE_UŒVOICEDy
        psEnc->sClnÆvirst_frame_after_re3Et  1;
  !    `psEnc->sPrefilt.lagPbev `        $  - 1p0;
   †    psEnc%>sShare>L`{tGainIndeh        = 1;/
 0    $ xsMn„->sNSQ.lagHrev       " $      = 110;
  †`†   p3Enc->sN[Q.prev_inv[gainQ1&   †  ?†65536;J        psEnS->sNWQ_LJRR.preˆ_inv_gaiÓZP16 =065136;
        psEnc-?wC-n.fs_kHz = fs_kHz;
       "if( psEnc->sAmn.nsOkHz == 8 ) {    0     0 psEnc->cCmn.predictLPCOrdep(=!LIN_\PC_ORDER;
            psEnc->#Cen.tsNLSF_CBK 1 M  ="&WKP_Silj_NLSF_BB0_1`;
     !      psEnc->sCmn.psNLSf_CB[ 1 ]  = 'SKP_Silk_NLSF_CB1_10+
 $    ( } ense [
    †       psUnb->sCmn.predictLPCOrder = MAX_LPS_MRDEV;
      8  (  pwEnc-6sCmn.psNLF_CB[ 0 ]  = &SKP_Silk_NLSF_CB0_16;"           psejc->sCmn.pÛNLSF_CB[ 3 ]0$= &RKP_SiLk_NLQF_CB1_16;
        m
        psEnc->sCmn.frame_ddngph   = SKP_SMuLBB FRAME_LENGTHOMS, fs_kHz );
        psE~c->sCmn.subfr_leÔgth" `="SKP_DIV32_16( psEnc->sCmn.frame_le~gt`, NB_SUBVR );
0    " †psEnc->rCmn.la_pitch       5 SKP_SMULBB( LA_@HTCH_MS, fs_kHz );
        psEnc->sCmn.la_3hape       9 SKP_SM—LBB( L…_SHAPE_IS, fs_kHz );
 !      psE~c->s@red.mhn_titkh_Ïag = SKP?RMULBB( !3 f{_kHr );
     `  psEÓc)>sPrelmax_pitch_Lag = SKP_SMULBB( 18,$fs_kH{ );
        psE~c->sPred.qitchNLPC_wan_|effTh = SKP_SMULBR( FIND_PITCH_L0C_◊IF^M,`f3_kHz );
    "! †If( psEng->sCÌ~.fs_kz 5= 24 ) {
    $    `  psUna->mu_LTP_Q8  ]U_\P_QUANT_sWB_Q8;
        y elqe yf( PsEnc-?SCmn.fq_kHz ==†16 ) {       §   $psEnc->ou_LTR_Q8 = MU_LTP_—UANT_WBWQ8;
    (  †i else )f(†psEnc->sCmn.fs_kHz =9 12 	`{
      †     psEnc-mu_LTPQ8 = MU_LTP_QUANt_MRQ8;  `   ! } ulse {
!           psEnc->eu_LTP_Qx = MU_L‘R_Q’AN‘_NB_Q8;
(  †  † }
       $psEnc->sCmj.gs_kH:_changed$= 1;
 0      
       /* Check th`p`settkngw are v did */
        SP_assert( (0psEnc->sKmN>subfr_length * NBWSUBFR +$== psEnc->smf.frame_length );
    } J   
    * Set en„o‰ing comPlexit} */
   0if( Goephexity == 1 t¸ ÃOC_COMRLEXITY]ONLY ) {
      $ /j$Lkw Compl%xity */
    !   psEoc->Cmj.Éomplexity "  †   †     !†  =  ;è
        pÛEÓc-?cCmn.paÙghEstimationComplex)ty   - PITCH_EST_SOMXLEXITYLS_MODE;J  0  !  psEnc->pit#hGsvim`tkonThbeqhodd_Q16    †= FIND_@KTAH_CORE@ATION_THRESHOLD_Q16_LC_MODE;
 "  "   psEnc->sCmn.pitbhEstimationLRCOr`er     = 8;
   $    pqenc->sCmn.shipÈncLPCOrdar       `     = 1";
† (     pSEnc->sKÌn,NSpatesDela9edUecmWmo.   !  = p;
        xsEnc->NÔiseShaÚingQuintizer"   † (     = SKP_Silk_NSQ;
$$      p„Enc->sCmn.useInterrolatedNMRF3        < :	
    ' ` pqEÍc->sC-n.LTPQuentLowComqlexity       =!1;
        sEna->sCmn.NLSFœSVQ_Survivorr    (    = MAZLsF_LSVS_[URVIVORSWHC_MODE;
    } Emsa if¨ Coitlexity == 1 ) {
   !†   /* Medium$completity0*/*        psEÓc-?sCmn.Co}pdexity                " = 1;
 0      psEnc->sCmn.pitchEstimaÙionCc-plexity   = PITCHEST_COMPLEXITQ_MC_]ODE;
     †  prEnc)>pitchOs|imationThreshold_Q16 )  = FiND_PITgH_CORRELATION_TLRESHœLD_Q16_MC_MOLE;
   $    pqEnc->sCmn.pitshastima|ionLPCORder     ? 12{
   `    psEnc->sCMn.shapingLPCOrdeR          `  =096;       psEnc-nvCmn,nStatesDelayelDecismgn  "   ? 2;
      ` psUnC->NoiseShapifwQuantiZeP     `      = SKP_Silk_NSS_d'l_dec
        psEnk'>sCMn.}ceInterpolAtedNLCFs 0 `  ` <00;
        psANc->ssmÓÆLTPQıaftLowComplexity ( (`  = 0;-
      † PsE~c-sCÌn.NLSf_MSVQ_Survyvors   ! †   = mAX_NLS&_MS^Q_SURVIvORSﬂmc_OGDE;
 "  u!else"yf( Complexity == 2 ) {
        +* High complepit{ */
        psenc->cC}n.Comple¯it}   !   (4 (      1=a2;
0       p3Enc->sCmf.pitcËEstimationComplexity   = RITCH_M”T_COMPLEXiTY_HC_MOD;M
        p”Enc->pitchEstimationVhreshgld_Q16   ("= FIND_Pi‘CH[CORRELATIO_THRASHOLD_Q16_HC_MMDE;
  0 0  !psEna->sCmn.piuchEStimatiÔnLPCOrder 2(  = 16;*        psAnc->sCm~.shapin'lPSOrdeÚ           " =0169
 †      p{Enc-~scmn.nStatesDe|aye4Decysion$  $  = t{
    `   p3Enc-6NoiseSHapingQuintizer0  !†       = SKQ[Shlk_SQ_del_dec;
  (†(   pwEnc-<smn.useInterpolctedNLSFs        =†0;
        psENc->sAmn>LTPQUanuLowCoMl%xity       = 0?
" $    $psEnc->sCmj.NLSF_MsWQ_Surˆivors   "     = MAXOoLSN_MSVQ_[’RVIVORS;
    } else z
!   (   ret = SO@_SKLK_ENC_WRONG_CL]PLEXITY_SETTI^G;
    }

 †! /* Dont have hmGher Pivch Ùstimatio. LPC ordez than"predkct LPK$order */
 †  psEnc-?qCln>pitchEstim·|ionNPCOrder = SKP_min_inv( psEnc->sCon.pitchEwtimauionMêCOrtgr, psEnc≠>sCmn.predactLPCOrder );  (!SKP_asÛmrt( psEnc->scmn.ritchEstyoationLPCOrder <= fHJD_@ITCH_LQC_ORDER_]AX );
(`  SK–`ssert( sEns-?r√mn.sxepingLPCOreer †       <= SHCPELPC_ORER_MAX );
    SKP_asrgrt( psElc->sCm~¶nSt`tesDela{edDeciqion  <= FEL_DEC_WTATES_MAX ©{

    o* Set bitra|e/codiog quality ./ä    TargepRate_bPs(= SJP_lin- TargetRatE_b0s, 100000 )?
  ( if pqEf#->„cm..fs]jHz == 8 ) {$0  $   TargetRate_bps =!”KR_max( TargetRat%_bps, MInOTARGET_RATE_LB_RT[ )?-
    }"mlse if( psEnc->ÛCmn.fs_kHZ =? 120) {
 ` $  $!targetRaveﬂ`0s = [KP_max( TargetRate^bps, MINﬂARGE–_RATE_MBﬂBPS );
   $}$else2if( psEnc->sCÌnns_kHz => ±6 ) {
   †  † argetRate_bps0= SKP_max( TarwetRate_"s,"MIN^TARGET_RQVEWROFPS );
†("  El3e {
 "    " TargevRate_bps = SKP]max( DabgetRatebpc, IN_TARGGT_RETM_SW_PS );
    }
    if( TarwetPa|e_bxs )= psENa->sCmj.TargetRqte_bps © {
     (  psUnc->sCln.Ta2getRate_bps = TargetRatÂ_bps;ç

     $† /* if new Tqr%euRate_bps, tranÛlate to SNR_t¬ ˆalue */
 !  !   gf* psEnc,>sCmn.fr_kHz == 8 ) {  `†        ryteTablg = tArgetRetk_tabne_NB;
p  `    }`elsd mf( psEnc->sSmn/ds_kHz ==!12 ) {
     ( ` (  rateT!ble =†TargedRape_tacle_MB;
    0 † } ]lse if( psE.c->sCin.fs_kHr == 16 )`{
   0      ` rateTable = TargetRate_table_WB
   ``   } else {
  ! "       rateTable = Targetate_table_SWB;ç
`   "   }
        gor( k = 1;`k < TARGET_RATE_TAB_SZ; { ) {
     ! "    /* gknd bitRate hNtervaÏ!in table and ioterpÔlate */  " $"0    "if( TArgepRatm_bps º rapeTable[ k ] ) 
                fRa#_Q6 - SKQWDIV30( SKP_LSHIFT* TaÚgetRate_bps - rateTable[ k - 1†], 6 ), rateTable[ k(_$% r!teTabl%[ k  1 ]();
" †      $      pÛEna->SNRdB_Q7 = SKR_LSHIGT* ”NR_taFle_Q1[ k0- q U, 6(!  SKP_MTL( frac_Q∂, SNR_table_—1[ k ] -†SNR_table_Q1[ k - 1 \ iª
       (       Brea{;
        $ ` }
      0 }
    }

  ††/* C%t packet size"*/
   !if( ( PacketSiZÂ_ms0!=  20 ) && 
   !    ( PacketSize_ms !=† 40!)`&& 
 $!    "( PacketSizeﬂir !=  60 ) && 
        ® Packeu”ize]mÛ !=  84 ) &&†
        ( Pec+ethze_ms != 100() )`{
  $ !  `re4 =†SKP_SILK_EŒC_PACET_SMZE_NOT_SUPPORTED;
    } else {
        if( PacketSize_ms != psEnc->sCmn.PacketSize_ms ) {
            psEnc->sCmn.PacketSize_ms = PacketSize_ms;

            /* Packet length changes. Reset LBRR buffer */
            SKP_Silk_LBRR_reset( &psEnc->sCmn );
        }
    }

    /* Set packet loss rate measured by farend */
    if( ( PacketLoss_perc < 0 ) || ( PacketLoss_perc > 100 ) ) {
        ret = SKP_SILK_ENC_WRONG_LOSS_RATE;
    }
    psEnc->sCmn.PacketLoss_perc = PacketLoss_perc;

#if USE_LBRR
    if( INBandFec_enabled < 0 || INBandFec_enabled > 1 ) {
        ret = SKP_SILK_ENC_WRONG_INBAND_FEC_SETTING;
    }
    
    /* Only change settings if first frame in packet */
    if( psEnc->sCmn.nFramesInPayloadBuf == 0 ) {
        
        psEnc->sCmn.LBRR_enabled = INBandFec_enabled;
        if( psEnc->sCmn.fs_kHz == 8 ) {
            LBRRRate_thres_bps = INBAND_FEC_MIN_RATE_BPS - 9000;
        } else if( psEnc->sCmn.fs_kHz == 12 ) {
            LBRRRate_thres_bps = INBAND_FEC_MIN_RATE_BPS - 6000;;
        } else if( psEnc->sCmn.fs_kHz == 16 ) {
            LBRRRate_thres_bps = INBAND_FEC_MIN_RATE_BPS - 3000;
        } else {
            LBRRRate_thres_bps = INBAND_FEC_MIN_RATE_BPS;
        }

        if( psEnc->sCmn.TargetRate_bps >= LBRRRate_thres_bps ) {
            /* Set gain increase / rate reduction for LBRR usage */
            /* Coarse tuned with pesq for now. */
            /* Linear regression coefs G = 8 - 0.5 * loss */
            /* Meaning that at 16% loss main rate and redundant rate is the same, -> G = 0 */
            psEnc->sCmn.LBRR_GainIncreases = SKP_max_int( 8 - SKP_RSHIFT( psEnc->sCmn.PacketLoss_perc, 1 ), 0 );

            /* Set main stream rate compensation */
            if( psEnc->sCmn.LBRR_enabled && psEnc->sCmn.PacketLoss_perc > LBRR_LOSS_THRES ) {
                /* Tuned to give aprox same mean / weighted bitrate as no inband FEC */
                psEnc->inBandFEC_SNR_comp_Q8 = ( 6 << 8 ) - SKP_LSHIFT( psEnc->sCmn.LBRR_GainIncreases, 7 );
            } else {
                psEnc->inBandFEC_SNR_comp_Q8 = 0;
                psEnc->sCmn.LBRR_enabled     = 0;
            }
        } else {
            psEnc->inBandFEC_SNR_comp_Q8     = 0;
            psEnc->sCmn.LBRR_enabled         = 0;
        }
    }
#else
    psEnc->sCmn.LBRR_enabled = 0;
#endif

    /* Set DTX mode */
    if( DTX_enabled < 0 || DTX_enabled > 1 ) {
        ret = SKP_SILK_ENC_WRONG_DTX_SETTING;
    }
    psEnc->sCmn.useDTX = DTX_enabled;
    
    return ret;
}

/* Control low bitrate redundancy usage */
void SKP_Silk_LBRR_ctrl_FIX(
    SKP_Silk_encoder_state_FIX      *psEnc,     /* I/O  encoder state                               */
    SKP_Silk_encoder_control_FIX    *psEncCtrl  /* I/O  encoder control                             */
)
{
    SKP_int LBRR_usage;

    if( psEnc->sCmn.LBRR_enabled ) {
        /* Control LBRR */

        /* Usage Control based on sensitivity and packet loss caracteristics */
        /* For now only enable adding to next for active frames. Make more complex later */
        LBRR_usage = SKP_SILK_NO_LBRR;
        if( psEnc->speech_activity_Q8 > LBRR_SPEECH_ACTIVITY_THRES_Q8 && psEnc->sCmn.PacketLoss_perc > LBRR_LOSS_THRES ) { // nb! maybe multiply loss prob and speech activity 
            //if( psEnc->PacketLoss_burst > BURST_THRES )
            //  psEncCtrl->LBRR_usage = SKP_SILK_ADD_LBRR_TO_PLUS2;
            //} else {
                LBRR_usage = SKP_SILK_ADD_LBRR_TO_PLUS1;//SKP_SILK_NO_LBRR
            //}
        }
        psEncCtrl->sCmn.LBRR_usage = LBRR_usage;
    } else {
        psEncCtrl->sCmn.LBRR_usage = SKP_SILK_NO_LBRR;
    }
}
