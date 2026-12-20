// Copyright TSAV. All Rights Reserved.
#include "Audio/TSAVAudio.h"

// Manufacturer nominal W/H/D in millimeters and net mass in kilograms. These are
// product envelopes, not packed sizes or allowable structural loads. Amp depths
// use the system spec sheets (exclude protruding cable ends and support rails).
// The X8 is 264 mm deep in the dimensioned drawing and system catalog. Some web
// copy pairs a conflicting metric value with 10.4 inches. Rack heights include
// the dolly. Meyer power supplies are DC distribution, not separate amplifiers.
const TArray<FTSAVAudioModel>& FTSAVAudioCatalog::All()
{
	static const TArray<FTSAVAudioModel> Catalog = []
	{
		TArray<FTSAVAudioModel> Models;
		using K = ETSAVAudioKind;
		auto Add = [&](const TCHAR* Id, const TCHAR* Name, K Kind, double W, double H, double D, double Kg,
			const TCHAR* Source = TEXT("https://meyersound.com/products/"), int32 Channels = 0, bool bDC = false)
		{
			FTSAVAudioModel& Item = Models.AddDefaulted_GetRef();
			Item.Id = Id;
			const bool bMeyer = Item.Id.StartsWith(TEXT("meyer-"));
			Item.Brand = bMeyer ? TEXT("Meyer Sound") : TEXT("L-Acoustics");
			Item.Model = Name;
			Item.Kind = Kind;
			Item.WidthCm = static_cast<float>(W * .1);
			Item.HeightCm = static_cast<float>(H * .1);
			Item.DepthCm = static_cast<float>(D * .1);
			Item.MassKg = static_cast<float>(Kg);
			// Touring rack dimensions include wheels while the published
			// net content mass may omit the optional cart. Check loaded weight.
			// Recessed subwoofers have different back-box / bracket options.
			Item.bEstimated = Item.Id.StartsWith(TEXT("la-larak")) ||
				Item.Id==TEXT("la-sb6r") || Item.Id==TEXT("la-sb10r");
			Item.bPowered = (bMeyer && Item.Id!=TEXT("meyer-650r2")) || Kind == K::Amp || Kind == K::Processor ||
				Item.Id==TEXT("la-108p") || Item.Id==TEXT("la-112p") || Item.Id==TEXT("la-sb15p");
			Item.bRemoteDC = bDC;
			Item.Channels = Channels;
			Item.Source = Source;
		};

		// Array
		Add(TEXT("meyer-pantherl"), TEXT("PANTHER-L"), K::Array, 969, 377, 565, 68);
		Add(TEXT("meyer-pantherm"), TEXT("PANTHER-M"), K::Array, 969, 377, 565, 68);
		Add(TEXT("meyer-pantherw"), TEXT("PANTHER-W"), K::Array, 969, 377, 565, 68);
		Add(TEXT("meyer-tigral"), TEXT("TIGRA-L"), K::Array, 862, 324, 565, 52);
		Add(TEXT("meyer-tigraw"), TEXT("TIGRA-W"), K::Array, 862, 324, 565, 52);
		Add(TEXT("meyer-lina"), TEXT("LINA"), K::Array, 515, 213, 389, 19.5);
		Add(TEXT("meyer-leopard"), TEXT("LEOPARD"), K::Array, 684, 282, 550, 34, TEXT("https://docs.meyersound.com/products/en/datasheet---leopard---leopard-m80.html"));
		Add(TEXT("meyer-leopardm80"), TEXT("LEOPARD-M80"), K::Array, 684, 282, 550, 34, TEXT("https://docs.meyersound.com/products/en/datasheet---leopard---leopard-m80.html"));
		Add(TEXT("meyer-lyon"), TEXT("LYON"), K::Array, 969, 377, 533, 90.3, TEXT("https://meyersound.com/public/brochures/leo-family.pdf#page=8"));
		Add(TEXT("meyer-leom"), TEXT("LEO-M"), K::Array, 1128, 453, 584, 120.2, TEXT("https://meyersound.com/public/brochures/leo-family.pdf#page=8"));
		Add(TEXT("la-k1"), TEXT("K1"), K::Array, 1342, 438, 520, 106, TEXT("https://www.l-acoustics.com/products/k1/"));
		Add(TEXT("la-k2"), TEXT("K2"), K::Array, 1338, 354, 400, 56, TEXT("https://www.l-acoustics.com/products/k2/"));
		Add(TEXT("la-k3"), TEXT("K3"), K::Array, 950, 357, 403, 43, TEXT("https://www.l-acoustics.com/products/k3/"));
		Add(TEXT("la-kara2"), TEXT("Kara II"), K::Array, 733, 252, 500, 26, TEXT("https://www.l-acoustics.com/products/kara-ii/"));
		Add(TEXT("la-kiva2"), TEXT("Kiva II"), K::Array, 525, 202, 357, 14, TEXT("https://www.l-acoustics.com/products/kiva-ii/"));
		Add(TEXT("la-l2"), TEXT("L2"), K::Array, 850, 1197, 559, 158, TEXT("https://www.l-acoustics.com/products/l2/"));
		Add(TEXT("la-l2d"), TEXT("L2D"), K::Array, 850, 1252, 559, 149, TEXT("https://www.l-acoustics.com/products/l2d/"));
		Add(TEXT("la-a10focus"), TEXT("A10 Focus"), K::Array, 581, 350, 367, 22, TEXT("https://www.l-acoustics.com/products/a10-focus/"));
		Add(TEXT("la-a10wide"), TEXT("A10 Wide"), K::Array, 581, 347, 367, 20, TEXT("https://www.l-acoustics.com/products/a10-wide/"));
		Add(TEXT("la-a15focus"), TEXT("A15 Focus"), K::Array, 764, 427, 522, 35, TEXT("https://www.l-acoustics.com/products/a15-focus/"));
		Add(TEXT("la-a15wide"), TEXT("A15 Wide"), K::Array, 764, 424, 525, 33, TEXT("https://www.l-acoustics.com/products/a15-wide/"));
		Add(TEXT("la-a10ifocus"), TEXT("A10i Focus"), K::Array, 569, 350, 367, 19, TEXT("https://www.l-acoustics.com/products/a10i-focus/"));
		Add(TEXT("la-a10iwide"), TEXT("A10i Wide"), K::Array, 569, 347, 366, 18, TEXT("https://www.l-acoustics.com/products/a10i-wide/"));
		Add(TEXT("la-a15ifocus"), TEXT("A15i Focus"), K::Array, 752, 427, 522, 32, TEXT("https://www.l-acoustics.com/products/a15i-focus/"));
		Add(TEXT("la-a15iwide"), TEXT("A15i Wide"), K::Array, 752, 424, 523, 29, TEXT("https://www.l-acoustics.com/products/a15i-wide/"));
		Add(TEXT("la-l1"), TEXT("L1"), K::Array, 1500, 1005, 750, 256, TEXT("https://www.l-acoustics.com/products/l1-system/"));
		Add(TEXT("la-l1d"), TEXT("L1D"), K::Array, 1500, 1167, 750, 239, TEXT("https://www.l-acoustics.com/products/l1-system/"));
		Add(TEXT("la-kara2i"), TEXT("Kara IIi"), K::Array, 701, 252, 403, 21, TEXT("https://www.l-acoustics.com/products/kara-iii/"));

		// Sub
		Add(TEXT("meyer-2100lfc"), TEXT("2100-LFC"), K::Sub, 1105, 616, 660, 106.6);
		Add(TEXT("meyer-1800lfc"), TEXT("1800-LFC"), K::Sub, 863, 582, 610, 90.3);
		Add(TEXT("meyer-750lfc"), TEXT("750-LFC"), K::Sub, 547, 519, 530, 47.6);
		Add(TEXT("meyer-usw121p"), TEXT("USW-121P"), K::Sub, 1321, 698, 622, 89.9);
		Add(TEXT("meyer-usw210p"), TEXT("USW-210P"), K::Sub, 305, 1050, 305, 25.4);
		Add(TEXT("meyer-usw112p"), TEXT("USW-112P"), K::Sub, 343, 597, 305, 20);
		Add(TEXT("meyer-usw112xp"), TEXT("USW-112XP"), K::Sub, 343, 597, 305, 20, TEXT("https://meyersound.com/products/"), 0, true);
		Add(TEXT("meyer-mm10ac"), TEXT("MM-10AC"), K::Sub, 483, 279, 305, 12.8);
		Add(TEXT("meyer-mm10acx"), TEXT("MM-10ACX"), K::Sub, 483, 279, 305, 14);
		Add(TEXT("meyer-mm10xp"), TEXT("MM-10XP"), K::Sub, 483, 279, 305, 12.1, TEXT("https://meyersound.com/products/"), 0, true);
		Add(TEXT("meyer-x400c"), TEXT("X-400C"), K::Sub, 787, 525, 528, 38.6);
		Add(TEXT("meyer-amiesub"), TEXT("Amie-Sub"), K::Sub, 609, 444, 482, 33.5);
		Add(TEXT("meyer-vlfc"), TEXT("VLFC"), K::Sub, 1388, 520, 838, 150.7);
		Add(TEXT("meyer-900lfc"), TEXT("900-LFC"), K::Sub, 697, 621, 632, 61.7, TEXT("https://docs.meyersound.com/products/en/datasheet---900-lfc.html"));
		Add(TEXT("meyer-900lfcr"), TEXT("900-LFC (rigged)"), K::Sub, 698, 621, 632, 72.1, TEXT("https://docs.meyersound.com/products/en/datasheet---900-lfc.html"));
		Add(TEXT("meyer-1100lfc"), TEXT("1100-LFC"), K::Sub, 1336, 520, 838, 112.9, TEXT("https://docs.meyersound.com/pdf/1100-lfc_ds_b3.pdf#page=4"));
		Add(TEXT("meyer-1100lfcr"), TEXT("1100-LFC (rigged)"), K::Sub, 1388, 520, 838, 129.3, TEXT("https://docs.meyersound.com/pdf/1100-lfc_ds_b3.pdf#page=4"));
		Add(TEXT("la-k1sb"), TEXT("K1-SB"), K::Sub, 1342, 438, 520, 83, TEXT("https://www.l-acoustics.com/products/k1-sb/"));
		Add(TEXT("la-ks28"), TEXT("KS28"), K::Sub, 1340, 550, 719, 79, TEXT("https://www.l-acoustics.com/products/ks28/"));
		Add(TEXT("la-ks21"), TEXT("KS21"), K::Sub, 764, 571, 601, 49, TEXT("https://www.l-acoustics.com/products/ks21/"));
		Add(TEXT("la-ks21i"), TEXT("KS21i"), K::Sub, 752, 569, 629, 46, TEXT("https://www.l-acoustics.com/products/ks21i/"));
		Add(TEXT("la-sb18"), TEXT("SB18"), K::Sub, 750, 553, 707, 52, TEXT("https://www.l-acoustics.com/products/sb18/"));
		Add(TEXT("la-sb15m"), TEXT("SB15m"), K::Sub, 580, 429, 520, 36, TEXT("https://www.l-acoustics.com/products/sb15m/"));
		Add(TEXT("la-sb10i"), TEXT("SB10i"), K::Sub, 539, 539, 169, 15, TEXT("https://www.l-acoustics.com/products/sb10i/"));
		Add(TEXT("la-sb6i"), TEXT("SB6i"), K::Sub, 360, 532, 99, 9, TEXT("https://www.l-acoustics.com/products/sb6i/"));
		Add(TEXT("la-syvalow"), TEXT("Syva Low"), K::Sub, 334, 849, 350, 29, TEXT("https://www.l-acoustics.com/products/syva-low/"));
		Add(TEXT("la-syvasub"), TEXT("Syva Sub"), K::Sub, 334, 849, 350, 27, TEXT("https://www.l-acoustics.com/products/syva-sub/"));
		Add(TEXT("la-cs1"), TEXT("CS1"), K::Sub, 1514, 588, 1117, 180, TEXT("https://www.l-acoustics.com/products/cs1/"));
		Add(TEXT("la-sb18iii"), TEXT("SB18 IIi"), K::Sub, 701, 540, 728, 48, TEXT("https://www.l-acoustics.com/products/sb18-iii/"));
		Add(TEXT("la-sb28"), TEXT("SB28"), K::Sub, 1300, 550, 700, 93, TEXT("https://www.l-acoustics.com/documentation/LOUDSPEAKERS/SB28/EN/Product%20Spec%20Sheet/SB28_SP_EN_6.0.pdf#page=1"));
		Add(TEXT("la-sb10r"), TEXT("SB10r"), K::Sub, 547, 539, 169, 13, TEXT("https://www.l-acoustics.com/products/sb10r/"));
		Add(TEXT("la-sb6r"), TEXT("SB6r"), K::Sub, 360, 532, 99, 7.5, TEXT("https://www.l-acoustics.com/products/sb6r/"));

		// Monitor
		Add(TEXT("meyer-mjf210"), TEXT("MJF-210"), K::Monitor, 589, 353, 531, 30.4);
		Add(TEXT("meyer-mjf208"), TEXT("MJF-208"), K::Monitor, 474, 322, 472, 21.3);
		Add(TEXT("la-x15hiq"), TEXT("X15 HiQ"), K::Monitor, 430, 580, 375, 21, TEXT("https://www.l-acoustics.com/products/x15-hiq/"));
		Add(TEXT("la-x12"), TEXT("X12"), K::Monitor, 430, 496, 375, 20, TEXT("https://www.l-acoustics.com/products/x12/"));

		// Fill
		Add(TEXT("meyer-ultrax80"), TEXT("ULTRA-X80"), K::Fill, 464, 864, 644, 62.6);
		Add(TEXT("meyer-ultrax82"), TEXT("ULTRA-X82"), K::Fill, 464, 864, 644, 62.6);
		Add(TEXT("meyer-ultrax40"), TEXT("ULTRA-X40"), K::Fill, 318, 567, 391, 23.6);
		Add(TEXT("meyer-ultrax42"), TEXT("ULTRA-X42"), K::Fill, 318, 567, 391, 23.6);
		Add(TEXT("meyer-ultrax20"), TEXT("ULTRA-X20"), K::Fill, 189, 484, 220, 12.3);
		Add(TEXT("meyer-ultrax20xp"), TEXT("ULTRA-X20XP"), K::Fill, 189, 484, 220, 12.3, TEXT("https://meyersound.com/products/"), 0, true);
		Add(TEXT("meyer-ultrax22"), TEXT("ULTRA-X22"), K::Fill, 189, 484, 220, 12.3);
		Add(TEXT("meyer-ultrax22xp"), TEXT("ULTRA-X22XP"), K::Fill, 189, 484, 220, 12.3, TEXT("https://meyersound.com/products/"), 0, true);
		Add(TEXT("meyer-ultrax23"), TEXT("ULTRA-X23"), K::Fill, 189, 484, 220, 12.3);
		Add(TEXT("meyer-ultrax23xp"), TEXT("ULTRA-X23XP"), K::Fill, 189, 484, 220, 12.3, TEXT("https://meyersound.com/products/"), 0, true);
		Add(TEXT("meyer-upqd1"), TEXT("UPQ-D1"), K::Fill, 483, 715, 462, 43);
		Add(TEXT("meyer-upqd2"), TEXT("UPQ-D2"), K::Fill, 483, 715, 462, 43);
		Add(TEXT("meyer-upqd3"), TEXT("UPQ-D3"), K::Fill, 483, 715, 462, 43);
		Add(TEXT("meyer-upm1p"), TEXT("UPM-1P"), K::Fill, 176, 457, 193, 10);
		Add(TEXT("meyer-upm1xp"), TEXT("UPM-1XP"), K::Fill, 174, 457, 196, 7.7, TEXT("https://meyersound.com/products/"), 0, true);
		Add(TEXT("meyer-up4slim"), TEXT("UP-4slim"), K::Fill, 109, 404, 144, 6.4, TEXT("https://meyersound.com/products/"), 0, true);
		Add(TEXT("meyer-mm4xpd"), TEXT("MM-4XPD"), K::Fill, 103, 103, 259, 2.4, TEXT("https://meyersound.com/products/"), 0, true);
		Add(TEXT("meyer-mm4xp"), TEXT("MM-4XP"), K::Fill, 103, 103, 145, 1.9, TEXT("https://meyersound.com/products/"), 0, true);
		Add(TEXT("meyer-ashby8c"), TEXT("Ashby-8C"), K::Fill, 321, 321, 225, 6.3, TEXT("https://meyersound.com/products/"), 0, true);
		Add(TEXT("meyer-ashby5c"), TEXT("Ashby-5C"), K::Fill, 227, 227, 182, 3.5, TEXT("https://meyersound.com/products/"), 0, true);
		Add(TEXT("meyer-astrya140"), TEXT("ASTRYA-140"), K::Fill, 739, 1828, 644, 140.6);
		Add(TEXT("meyer-acheron80"), TEXT("Acheron 80"), K::Fill, 787, 889, 521, 78.5);
		Add(TEXT("meyer-acheron100"), TEXT("Acheron 100"), K::Fill, 787, 889, 521, 78.5);
		Add(TEXT("meyer-acheronstudio"), TEXT("Acheron Studio"), K::Fill, 645, 782, 406, 51.3);
		Add(TEXT("meyer-acherondesigner"), TEXT("Acheron Designer"), K::Fill, 483, 645, 380, 34.5);
		Add(TEXT("meyer-amie"), TEXT("Amie"), K::Fill, 229, 389, 336, 11.3);
		Add(TEXT("meyer-hms15ac"), TEXT("HMS-15AC"), K::Fill, 483, 739, 318, 29);
		Add(TEXT("meyer-hms15"), TEXT("HMS-15"), K::Fill, 483, 739, 318, 27.2, TEXT("https://meyersound.com/products/"), 0, true);
		Add(TEXT("meyer-hms12"), TEXT("HMS-12"), K::Fill, 427, 638, 248, 19.5, TEXT("https://meyersound.com/products/"), 0, true);
		Add(TEXT("meyer-hms10"), TEXT("HMS-10"), K::Fill, 394, 495, 317, 11.9, TEXT("https://meyersound.com/products/"), 0, true);
		Add(TEXT("meyer-hms5"), TEXT("HMS-5"), K::Fill, 381, 316, 245, 8.3, TEXT("https://meyersound.com/products/"), 0, true);
		Add(TEXT("meyer-jm1p"), TEXT("JM-1P"), K::Fill, 427, 916, 744, 66.68, TEXT("https://docs.meyersound.com/products/en/datasheet---jm-1p.html"));
		Add(TEXT("la-syva"), TEXT("Syva"), K::Fill, 144, 1301, 209, 21, TEXT("https://www.l-acoustics.com/products/syva/"));
		Add(TEXT("la-x8"), TEXT("X8"), K::Fill, 250, 424, 264, 12, TEXT("https://prdstglaxxwe001.blob.core.windows.net/webapp-lacoustics/documentation/GLOBAL/EN/Catalog/catalog.pdf"));
		Add(TEXT("la-x6i"), TEXT("X6i"), K::Fill, 187, 362, 170, 6.3, TEXT("https://www.l-acoustics.com/products/x6i/"));
		Add(TEXT("la-x4i"), TEXT("X4i"), K::Fill, 116, 116, 99, 1, TEXT("https://www.l-acoustics.com/products/x4i/"));
		Add(TEXT("la-x8i"), TEXT("X8i"), K::Fill, 240, 480, 217, 11, TEXT("https://www.l-acoustics.com/products/x8i/"));
		Add(TEXT("la-5xt"), TEXT("5XT"), K::Fill, 165, 165, 165, 3.5, TEXT("https://www.l-acoustics.com/products/5xt/"));
		Add(TEXT("la-soka"), TEXT("Soka"), K::Fill, 99, 1065, 99, 9.4, TEXT("https://www.l-acoustics.com/products/soka/"));

		// Amp
		Add(TEXT("la-la12x"), TEXT("LA12X"), K::Amp, 483, 88, 419.1, 14.5, TEXT("https://www.l-acoustics.com/products/la12x/"), 4);
		Add(TEXT("la-la4x"), TEXT("LA4X"), K::Amp, 483, 88, 406, 11.3, TEXT("https://www.l-acoustics.com/products/la4x/"), 4);
		Add(TEXT("la-la716"), TEXT("LA7.16"), K::Amp, 483, 88, 510, 15.8, TEXT("https://www.l-acoustics.com/products/la7-16/"), 16);
		Add(TEXT("la-la716i"), TEXT("LA7.16i"), K::Amp, 483, 88, 411, 14.5, TEXT("https://www.l-acoustics.com/products/la7-16i/"), 16);
		Add(TEXT("la-la116i"), TEXT("LA1.16i"), K::Amp, 483, 44, 411, 5.6, TEXT("https://www.l-acoustics.com/products/la1-16i/"), 16);
		Add(TEXT("la-la2xi"), TEXT("LA2Xi"), K::Amp, 483, 44.45, 265, 4.4, TEXT("https://www.l-acoustics.com/products/la2xi/"), 4);
		Add(TEXT("la-la8"), TEXT("LA8"), K::Amp, 483, 88, 420, 12.2, TEXT("https://static.rt-events.fr/document/fiche-technique-l-acoustics-la8-en-1.pdf#page=1"), 4);
		Add(TEXT("la-la4"), TEXT("LA4"), K::Amp, 483, 88, 420, 11.1, TEXT("https://static.rt-events.fr/document/dossier-technique-la4_pi_ml_2-0.pdf#page=8"), 4);
		Add(TEXT("la-larak3"), TEXT("LA-RAK III"), K::Amp, 609, 662, 580, 117.5, TEXT("https://www.l-acoustics.com/electronics/"), 48);
		Add(TEXT("la-larak2avb"), TEXT("LA-RAK II AVB"), K::Amp, 609, 662, 580, 101.5, TEXT("https://www.l-acoustics.com/products/la-rak-ii-avb/"), 12);

		// Processor
		Add(TEXT("meyer-galaxy816"), TEXT("Galileo GALAXY 816"), K::Processor, 483, 88, 410, 7.6, TEXT("https://docs.meyersound.com/products/en/datasheet---galileo-galaxy-816.html"));
		Add(TEXT("meyer-galaxy408"), TEXT("Galileo GALAXY 408"), K::Processor, 483, 44, 410, 6, TEXT("https://docs.meyersound.com/products/en/datasheet---galileo-galaxy-408.html"));
		Add(TEXT("meyer-nadiacp"), TEXT("NADIA-CP"), K::Processor, 429, 132, 414, 12.5, TEXT("https://docs.meyersound.com/products/en/datasheet---nadia-cp.html"));
		Add(TEXT("meyer-nadiaao16"), TEXT("NADIA-AO16"), K::Processor, 483, 88, 412, 7.44, TEXT("https://docs.meyersound.com/products/en/datasheet---nadia-ao16.html"));
		Add(TEXT("meyer-nadiaai12"), TEXT("NADIA-AI12"), K::Processor, 483, 44, 412, 2.22, TEXT("https://docs.meyersound.com/products/en/datasheet---nadia-ai12.html"));
		Add(TEXT("meyer-mps488x"), TEXT("MPS-488X DC supply"), K::Processor, 483, 44, 412, 6.9, TEXT("https://docs.meyersound.com/products/en/datasheet---mps-488x.html"));
		Add(TEXT("meyer-mps482hp"), TEXT("MPS-482HP DC supply"), K::Processor, 216, 47, 219, 2, TEXT("https://docs.meyersound.com/pdf/mps-482hp_ds_a4.pdf#page=4"));
		Add(TEXT("la-p1"), TEXT("P1"), K::Processor, 483, 44.5, 275, 3.7, TEXT("https://www.l-acoustics.com/products/p1/"));
		Add(TEXT("la-ls10"), TEXT("LS10 AVB switch"), K::Processor, 216, 42, 133, 1.5, TEXT("https://www.l-acoustics.com/products/ls10/"));
		Add(TEXT("la-lisa2"), TEXT("L-ISA Processor II"), K::Processor, 483, 133.35, 458, 11, TEXT("https://www.l-acoustics.com/products/l-isa-processor-ii/"));
		Add(TEXT("la-lc16d"), TEXT("LC16D"), K::Processor, 483, 44.45, 135.9, 2, TEXT("https://www.l-acoustics.com/documentation/ELECTRONICS/LC16D/EN/System%20Spec%20Sheet/LC16D_SPS_EN_1.0.pdf#page=6"));

		// Legacy rental equipment. The original data sheets, including
		// mirrored manufacturer manuals, cover superseded models.
		Add(TEXT("meyer-mica"), TEXT("MICA"), K::Array, 1052, 340, 452, 68.04, TEXT("https://tcfurlong.com/wp-content/uploads/Meyer-Sound-MICA-Rental-Manual.pdf#page=41"));
		Add(TEXT("meyer-milo"), TEXT("MILO"), K::Array, 1372, 368, 559, 106.6, TEXT("https://jonssilberstein.com/wp-content/files_mf/1451877602MEYERSOUNDmilo.pdf#page=8"));
		Add(TEXT("meyer-milo120"), TEXT("MILO 120"), K::Array, 1372, 368, 559, 106.6, TEXT("https://cdn-docs.av-iq.com/instructions/Meyer%20Sound%20MILO%20120%20Operating%20Instructions.pdf#page=43"));
		Add(TEXT("meyer-milo60"), TEXT("MILO 60"), K::Array, 1372, 368, 559, 106.6, TEXT("https://docs.meyersound.com/products/en/legacy.html"));
		Add(TEXT("meyer-melodie"), TEXT("M'elodie"), K::Array, 724.84, 233.31, 323.85, 28.12, TEXT("https://docs.meyersound.com/products/en/legacy.html"));
		Add(TEXT("meyer-mina"), TEXT("MINA"), K::Array, 515, 213, 389, 18.69, TEXT("https://soundmk.ch/images/docs/datasheet-meyer/mina_ds.pdf#page=2"));
		Add(TEXT("meyer-mjf212a"), TEXT("MJF-212A"), K::Monitor, 688, 409, 584, 49, TEXT("https://tcfurlong.com/wp-content/uploads/Meyer-Sound-MJF-212A-Rental-Spec-Sheet.pdf#page=1"));
		Add(TEXT("meyer-um1p"), TEXT("UM-1P"), K::Monitor, 419, 568, 392, 34.93, TEXT("https://prggear.com/wp-content/uploads/2016/05/Meyer-Sound-UM-1P-Data-Sheet.pdf#page=1"));
		Add(TEXT("meyer-um100p"), TEXT("UM-100P"), K::Monitor, 419, 568, 392, 34.93, TEXT("https://www.macsound.it/wp-content/uploads/2020/02/97-288-SchedeTecniche.pdf#page=152"));
		Add(TEXT("meyer-upa1p"), TEXT("UPA-1P"), K::Fill, 368, 569, 363, 34.93, TEXT("https://warehousesound.com/r/meyersoundUPA1P.pdf#page=2"));
		Add(TEXT("meyer-upa2p"), TEXT("UPA-2P"), K::Fill, 368, 569, 363, 34.93, TEXT("https://base.ren-ting.com/pictures/prod_pdf/1000029.pdf#page=3"));
		Add(TEXT("meyer-upj1p"), TEXT("UPJ-1P"), K::Fill, 283, 571, 311, 20.87, TEXT("https://jamglobal.de/WebRoot/Store30/Shops/84000080/63C2/9A31/B4C3/09E9/D652/0A0C/6D10/5B2B/upj-ds_c5.pdf#page=4"));
		Add(TEXT("meyer-upjunior"), TEXT("UPJunior"), K::Fill, 229, 484, 259, 12.7, TEXT("https://static.bazelmans.com/assets/Documenten/upjunior_ds_c.pdf?v=1685440014#page=4"));
		Add(TEXT("meyer-upq1p"), TEXT("UPQ-1P"), K::Fill, 483, 718, 462, 49, TEXT("https://audiodynamic.com/wp-content/uploads/2019/05/upq-1p.pdf#page=1"));
		Add(TEXT("meyer-upq2p"), TEXT("UPQ-2P"), K::Fill, 483, 718, 462, 49, TEXT("https://static.bazelmans.com/assets/Product-informatie-UPQ-2P.pdf?v=1634827236#page=1"));
		Add(TEXT("meyer-500hp"), TEXT("500-HP"), K::Sub, 674, 463, 572, 60.32, TEXT("https://warehousesound.com/r/meyersound500HP.pdf#page=1"));
		Add(TEXT("meyer-600hp"), TEXT("600-HP"), K::Sub, 1052, 572, 559, 82.55, TEXT("https://img.musicworld.bg/pdf/i/1/6/2/22261/600-HP.pdf#page=1"));
		Add(TEXT("meyer-700hp"), TEXT("700-HP"), K::Sub, 1167, 572, 762, 92.53, TEXT("https://tcfurlong.com/wp-content/uploads/Meyer-Sound-700-HP-Rental-Spec-Sheet.pdf#page=1"));
		Add(TEXT("meyer-msl4"), TEXT("MSL-4"), K::Fill, 540, 914, 762, 81.65, TEXT("https://www.studiotec.fi/studiotec/sites/default/files/documents/flc.pdf#page=74"));
		Add(TEXT("meyer-cq1"), TEXT("CQ-1"), K::Fill, 533, 762, 564, 58.97, TEXT("https://tcfurlong.com/wp-content/uploads/Meyer-CQ-1-Rental-Spec-Sheet.pdf#page=1"));
		Add(TEXT("meyer-cq2"), TEXT("CQ-2"), K::Fill, 533, 762, 564, 58.97, TEXT("https://tcfurlong.com/wp-content/uploads/Meyer-CQ-2-Rental-Spec-Sheet.pdf#page=1"));
		Add(TEXT("meyer-m3d"), TEXT("M3D"), K::Array, 1372, 508, 775, 188, TEXT("https://docs.meyersound.com/products/en/legacy.html"));
		Add(TEXT("meyer-m2d"), TEXT("M2D"), K::Array, 991, 308, 444, 52.62, TEXT("https://cdn-docs.av-iq.com/dataSheet/Meyer%20Sound%20M2D%20Data%20Sheet.pdf#page=2"));
		Add(TEXT("meyer-m1d"), TEXT("M1D"), K::Array, 585, 181, 216, 14.06, TEXT("https://mp-music.de/wp-content/uploads/2016/03/meyer-sound-m1d-datenblatt.pdf#page=1"));
		Add(TEXT("la-arcsii"), TEXT("ARCS II"), K::Fill, 439, 820, 652, 50, TEXT("https://static.audiobizz.eu/files/pdf_specs/LA07105.pdf#page=1"));
		Add(TEXT("la-arcswide"), TEXT("ARCS WIDE"), K::Fill, 365, 759, 444, 36, TEXT("https://audiosolvation.nl/wp-content/uploads/2022/05/ARCSWIDE_PI_ML.pdf#page=5"));
		Add(TEXT("la-arcsfocus"), TEXT("ARCS FOCUS"), K::Fill, 365, 759, 444, 38, TEXT("https://cdn-docs.av-iq.com/dataSheet/ARCSFOCUS_Datasheet.pdf#page=1"));
		Add(TEXT("la-kudo"), TEXT("KUDO"), K::Array, 876, 356, 689, 87, TEXT("https://www.novelty.fr/wp-content/uploads/downloaded/downloads/materiel_fiches_techniques/l-acoustics_kudo_ft.pdf#page=1"));
		Add(TEXT("la-kara"), TEXT("KARA"), K::Array, 730, 250, 482, 26, TEXT("https://www.nt-event.fr/wp-content/uploads/2018/03/l-acoustics_kara_manuel.pdf#page=26"));
		Add(TEXT("la-vdosc"), TEXT("V-DOSC"), K::Array, 1300, 434, 565, 108, TEXT("https://www.bestecaudio.com/wp-content/uploads/v-dosc-manual_j-v4.pdf#page=162"));
		Add(TEXT("la-dvdosc"), TEXT("dV-DOSC"), K::Array, 695, 258, 476, 31.8, TEXT("https://cdn-docs.av-iq.com/dataSheet/DV-DOSC.pdf#page=1"));
		Add(TEXT("la-sb218"), TEXT("SB218"), K::Sub, 1300, 550, 700, 106, TEXT("https://www.soundbroker.com/infolinks/lacoustic_sb218.pdf#page=2"));
		Add(TEXT("la-12xt"), TEXT("12XT"), K::Fill, 410, 540, 389, 29, TEXT("https://www.la-bs.com/Objets/12XT_me.pdf#page=24"));
		Add(TEXT("la-8xt"), TEXT("8XT"), K::Fill, 250, 422, 271, 11, TEXT("https://www.la-bs.com/Objets/8XT_me.pdf#page=19"));
		Add(TEXT("la-115xthiq"), TEXT("115XT HiQ"), K::Monitor, 580, 365, 440, 28.5, TEXT("https://www.la-bs.com/Objets/115XTHIQ_me.pdf#page=18"));
		Add(TEXT("la-108p"), TEXT("108P"), K::Fill, 250, 421, 299, 13, TEXT("https://siamsoundstore.com/wp-content/uploads/2023/04/L-acoustics_108P_Datasheet_siamsoundstore.pdf#page=1"));
		Add(TEXT("la-112p"), TEXT("112P"), K::Fill, 410, 540, 390, 32, TEXT("https://cdn-docs.av-iq.com/dataSheet/112P_Datasheet.pdf#page=1"));
		Add(TEXT("la-kiva"), TEXT("KIVA"), K::Array, 520, 175, 358, 13, TEXT("https://www.edelmat.de/pdf/Anleitung/L-Acoustics-Kiva.pdf#page=22"));
		Add(TEXT("la-kilo"), TEXT("KILO"), K::Sub, 520, 353, 358, 19, TEXT("https://www.magnum.fr/download/materiel_manuels/l-acoustis_kilo_manuel.pdf#page=17"));
		Add(TEXT("la-sb15p"), TEXT("SB15P"), K::Sub, 520, 445, 520, 36, TEXT("https://static.audiobizz.eu/files/pdf_handleiding/LA16501.pdf#page=37"));
		Add(TEXT("la-sb118"), TEXT("SB118"), K::Sub, 800, 442, 820, 61, TEXT("https://www.s2a-production.com/wp-content/uploads/2023/06/Notice-caisson-L-Acoustics-SB-118.pdf#page=26"));
		Add(TEXT("la-dvsub"), TEXT("dV-SUB"), K::Sub, 695, 708, 695, 93, TEXT("https://manuals.plus/m/d299e1557ab5c0cae5ae1acad759b5397e28ddcaa832c9045b5a2ab15a2bd96d.pdf#page=1"));
		Add(TEXT("la-sb18m"), TEXT("SB18m"), K::Sub, 759, 543, 717, 62, TEXT("https://www.avc-group.com/assets/products/L-Acoustics/pdf/lacoustics-um-sb18.pdf#page=17"));
		Add(TEXT("meyer-m1dsub"), TEXT("M1D-Sub"), K::Sub, 575, 330, 445, 31.75, TEXT("https://mp-music.de/wp-content/uploads/2016/03/meyer-sound-m1d-sub-datenblatt.pdf#page=1"));
		Add(TEXT("meyer-m2dsub"), TEXT("M2D-Sub"), K::Sub, 991, 610, 445, 78.47, TEXT("https://www.liparapro.com/pdf/msu.pdf#page=2"));
		Add(TEXT("meyer-m3dsub"), TEXT("M3D-Sub"), K::Sub, 1372, 508, 775, 179.17, TEXT("https://cdn-docs.av-iq.com/dataSheet/Meyer%20Sound%20M3D%20Sub%20Data%20Sheet.pdf#page=1"));
		Add(TEXT("meyer-650p"), TEXT("650-P"), K::Sub, 762, 1143, 571.5, 100, TEXT("https://www.gmm.bz/audiovideoluce/650-p_ds.pdf#page=2"));
		Add(TEXT("meyer-650r2"), TEXT("650-R2"), K::Sub, 762, 1143, 571.5, 79.8, TEXT("https://usermanual.wiki/Meyer-Sound/MeyerSoundReinforcementSubwoofer650R2UsersManual555597.395598934.pdf#page=2"));
		Add(TEXT("meyer-usw1p"), TEXT("USW-1P"), K::Sub, 787, 548, 541, 62.14, TEXT("https://tcfurlong.com/wp-content/uploads/Meyer-Sound-USW-1P-Rental-Spec-Sheet.pdf#page=1"));
		Add(TEXT("meyer-upm2p"), TEXT("UPM-2P"), K::Fill, 174, 457, 196, 9.53, TEXT("https://docs.meyersound.com/products/docs/upm-oi_d2.pdf#page=31"));
		Add(TEXT("meyer-ums1p"), TEXT("UMS-1P"), K::Sub, 578, 415, 445, 37.65, TEXT("https://cdn-docs.av-iq.com/instructions/Meyer%20Sound%20UMS-1P%20Operating%20Instructions.pdf#page=10"));
		return Models;
	}();
	return Catalog;
}

const FTSAVAudioModel* FTSAVAudioCatalog::Find(const FString& Id)
{
	return All().FindByPredicate([&](const FTSAVAudioModel& Model)
	{
		return Model.Id.Equals(Id, ESearchCase::IgnoreCase);
	});
}

