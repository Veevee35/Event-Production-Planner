// Common passenger hubs. Keep the zone name, never a fixed UTC offset.
// Local corrections and additional airports live with the warehouse.
(function(root){
'use strict';
const groups={
  'America/Chicago':'MSP DLH RST STC BJI BRD HIB INL TVF ORD MDW RFD STL MCI DSM CID DBQ MLI FSD FAR MOT BIS GFK GRB ATW CWA EAU LSE MSN MKE OMA LNK ICT OKC TUL DFW DAL AUS SAT IAH HOU LBB AMA MAF BRO HRL MFE CRP LIT XNA BNA MEM HSV BHM JAN MSY GPT MOB PNS VPS BTR SGF',
  'America/New_York':'JFK LGA EWR HPN SWF ISP PHL ABE MDT PIT ERI CLE CAK CMH DAY CVG BUF ROC SYR ALB BTV BOS PVD MHT BDL PWM BGR IAD DCA BWI RIC ORF ROA CHS GSP CAE SAV ATL CLT GSO RDU ILM TYS CHA TRI AVL JAX TPA MCO SFB PBI FLL MIA EYW RSW SRQ TLH LEX',
  'America/Kentucky/Louisville':'SDF',
  'America/Indiana/Indianapolis':'IND FWA SBN',
  'America/Detroit':'DTW GRR FNT LAN MBS TVC',
  'America/Denver':'DEN COS ABQ SAF ELP SLC BZN BIL MSO GTF JAC RAP ASE EGE GJT HDN',
  'America/Boise':'BOI',
  'America/Phoenix':'PHX TUS AZA FLG',
  'America/Los_Angeles':'LAX SAN SFO SJC OAK SMF FAT PSP ONT BUR LGB SNA SBA RNO LAS PDX EUG SEA GEG BLI PAE',
  'America/Anchorage':'ANC FAI','America/Juneau':'JNU',
  'Pacific/Honolulu':'HNL KOA LIH OGG ITO',
  'America/Toronto':'YYZ YTZ YOW YUL YQB YHM YXU',
  'America/Winnipeg':'YWG','America/Regina':'YQR YXE','America/Edmonton':'YYC YEG',
  'America/Vancouver':'YVR YYJ YLW','America/Halifax':'YHZ','America/St_Johns':'YYT',
  'America/Mexico_City':'MEX NLU GDL PVR','America/Monterrey':'MTY','America/Cancun':'CUN TQO',
  'America/Mazatlan':'SJD','America/Tijuana':'TIJ',
  'America/Puerto_Rico':'SJU','America/Santo_Domingo':'PUJ SDQ','America/Nassau':'NAS',
  'America/Jamaica':'MBJ KIN','America/Costa_Rica':'SJO LIR','America/Panama':'PTY',
  'America/Guatemala':'GUA','America/El_Salvador':'SAL','America/Bogota':'BOG MDE CTG',
  'America/Lima':'LIM CUZ','America/Guayaquil':'UIO GYE','America/Santiago':'SCL',
  'America/Sao_Paulo':'GRU CGH VCP GIG SDU BSB','America/Argentina/Buenos_Aires':'EZE AEP',
  'Europe/London':'LHR LGW STN LTN LCY MAN BHX EDI GLA BRS BFS',
  'Europe/Dublin':'DUB SNN','Atlantic/Reykjavik':'KEF','Europe/Lisbon':'LIS OPO',
  'Europe/Paris':'CDG ORY NCE LYS MRS TLS','Europe/Amsterdam':'AMS','Europe/Brussels':'BRU',
  'Europe/Berlin':'FRA BER MUC DUS HAM CGN STR','Europe/Zurich':'ZRH GVA',
  'Europe/Madrid':'MAD BCN AGP VLC PMI','Europe/Rome':'FCO CIA MXP LIN VCE NAP BGY',
  'Europe/Athens':'ATH','Europe/Vienna':'VIE','Europe/Prague':'PRG','Europe/Budapest':'BUD',
  'Europe/Warsaw':'WAW KRK','Europe/Bucharest':'OTP','Europe/Copenhagen':'CPH',
  'Europe/Oslo':'OSL','Europe/Stockholm':'ARN','Europe/Helsinki':'HEL',
  'Europe/Istanbul':'IST SAW','Europe/Moscow':'SVO DME VKO',
  'Africa/Cairo':'CAI','Africa/Casablanca':'CMN RAK','Africa/Johannesburg':'JNB CPT',
  'Africa/Nairobi':'NBO','Africa/Lagos':'LOS','Africa/Addis_Ababa':'ADD',
  'Asia/Dubai':'DXB DWC AUH','Asia/Qatar':'DOH','Asia/Jerusalem':'TLV','Asia/Riyadh':'RUH JED',
  'Asia/Kolkata':'DEL BOM BLR HYD MAA CCU','Asia/Bangkok':'BKK DMK HKT','Asia/Singapore':'SIN',
  'Asia/Kuala_Lumpur':'KUL','Asia/Manila':'MNL','Asia/Jakarta':'CGK','Asia/Makassar':'DPS',
  'Asia/Ho_Chi_Minh':'SGN HAN','Asia/Hong_Kong':'HKG','Asia/Taipei':'TPE TSA',
  'Asia/Shanghai':'PVG SHA PEK PKX CAN SZX CTU TFU','Asia/Tokyo':'HND NRT KIX NGO ITM CTS',
  'Asia/Seoul':'ICN GMP PUS','Australia/Sydney':'SYD','Australia/Melbourne':'MEL',
  'Australia/Brisbane':'BNE OOL CNS','Australia/Adelaide':'ADL','Australia/Perth':'PER',
  'Pacific/Auckland':'AKL CHC WLG ZQN','Pacific/Fiji':'NAN','Pacific/Guam':'GUM'
};
const data=Object.create(null);
for(const [zone,codes] of Object.entries(groups))for(const code of codes.split(' '))data[code]=zone;
root.TSAVAirports=Object.freeze(data);
if(typeof module!=='undefined')module.exports=root.TSAVAirports;
})(globalThis);
