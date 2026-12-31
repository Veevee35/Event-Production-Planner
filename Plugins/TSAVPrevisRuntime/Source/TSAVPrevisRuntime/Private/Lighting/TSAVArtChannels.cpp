// Copyright TSAV. All Rights Reserved.
#include "Lighting/TSAVArtChannels.h"

#include "TSAVDMXFixture.h"
#include "TSAVDMXFixtureCatalog.h"
#include "Dom/JsonObject.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Library/DMXEntityFixtureType.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/Csv/CsvParser.h"

namespace TSAVArtChannels
{
	namespace Private
	{
		struct FRange
		{
			double Low = 0, High = 0;
			double Map(double Value) const { return Low + (High-Low)*Value; }
		};

		// A shutter, iris, wheel or gobo index may occupy only the first few
		// slots of its byte. Scaling every knob to 255 can start a pulse or spin.
		struct FChart
		{
			FRange Open, Strobe, Iris, Index, Spin, PrismIndex, Gobo, Color, Prism;
		};

		static const FChart& Chart(FName Definition, const FString& Mode)
		{
			static const TMap<FString,FChart> Charts = []()
			{
				TMap<FString,FChart> Result;
				FString Text;
				TSharedPtr<FJsonObject> Root;
				if (!FFileHelper::LoadFileToString(Text, *(FPaths::RootDir()/TEXT("ShowFixtures/OutputRanges.json"))) &&
					!FFileHelper::LoadFileToString(Text, *(FPaths::ProjectDir()/TEXT("Build/ShowFixtures/OutputRanges.json"))))
					return Result;
				if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Root) || !Root) return Result;
				for (const auto& Pair : Root->Values)
				{
					if (!Pair.Value || Pair.Value->Type!=EJson::Object) continue;
					const auto Data = Pair.Value->AsObject();
					auto Range = [&Data](const TCHAR* Group, const TCHAR* Type)
					{
						const TSharedPtr<FJsonObject>* Part = nullptr;
						const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
						double A=0, B=0;
						if (Data->TryGetObjectField(Group,Part) && (*Part)->TryGetArrayField(Type,Values) && Values->Num()==2
							&& (*Values)[0]->TryGetNumber(A) && (*Values)[1]->TryGetNumber(B)
							&& A>=0 && B>=0 && A<=1 && B<=1) return FRange{A,B};
						return FRange{};
					};
					FChart& Item = Result.Add(FString(*Pair.Key).ToLower());
					Item.Open = Range(TEXT("shutter"),TEXT("open"));
					Item.Strobe = Range(TEXT("shutter"),TEXT("strobe"));
					Item.Iris = Range(TEXT("iris"),TEXT("iris"));
					Item.Index = Range(TEXT("goboaxis"),TEXT("index"));
					Item.Spin = Range(TEXT("goboaxis"),TEXT("spin"));
					Item.PrismIndex = Range(TEXT("prismaxis"),TEXT("index"));
					Item.Gobo = Range(TEXT("gobo"),TEXT("wheel"));
					Item.Color = Range(TEXT("colorwheel"),TEXT("wheel"));
					Item.Prism = Range(TEXT("prism"),TEXT("wheel"));
				}
				return Result;
			}();
			static const FChart Empty;
			const FChart* Found = Charts.Find((Definition.ToString()+TEXT("\n")+Mode).ToLower());
			return Found ? *Found : Empty;
		}

		// Repeated controls in the supplement and GDTF importer are named
		// ColorAdd_R_2 etc. A group look drives every bank, not just bank 1.
		static FName Key(FName Name)
		{
			if (Name.GetNumber()!=0) Name = FName(*Name.GetPlainNameString());
			const FName K(*ATSAVDMXFixture::CanonicalizeAttribute(Name));
			if (K==TEXT("white")) return TEXT("coloraddw");
			if (K==TEXT("warmwhite")) return TEXT("coloraddww");
			if (K==TEXT("coolwhite")) return TEXT("coloraddcw");
			if (K==TEXT("amber")) return TEXT("coloradda");
			if (K==TEXT("coloraddmasterr")) return TEXT("red");
			if (K==TEXT("coloraddmasterg")) return TEXT("green");
			if (K==TEXT("coloraddmasterb")) return TEXT("blue");
			if (K==TEXT("prism1posrotate")) return TEXT("prismrotation");
			return K;
		}

		static bool Emitter(FName K)
		{
			static const TSet<FName> Keys = {
				TEXT("red"),TEXT("green"),TEXT("blue"),TEXT("coloraddw"),TEXT("coloraddww"),
				TEXT("coloraddcw"),TEXT("coloradda"),TEXT("coloradduv"),TEXT("coloraddry"),
				TEXT("coloraddgy"),TEXT("coloraddgc"),TEXT("coloraddc"),TEXT("coloraddbc"),
				TEXT("coloraddbm"),TEXT("coloraddm"),TEXT("coloraddy"),TEXT("coloraddl"),
				TEXT("coloradddr"),TEXT("coloraddi"),TEXT("coloraddo")
			};
			return Keys.Contains(K);
		}

		static FName Opposite(FName K)
		{
			if (K==TEXT("red")) return TEXT("cyan");
			if (K==TEXT("green")) return TEXT("magenta");
			if (K==TEXT("blue")) return TEXT("yellow");
			if (K==TEXT("cyan")) return TEXT("red");
			if (K==TEXT("magenta")) return TEXT("green");
			if (K==TEXT("yellow")) return TEXT("blue");
			return NAME_None;
		}

		struct FArtFrame
		{
			const FDMXNormalizedAttributeValueMap& Values;
			const FChart& Ranges;
			const int32 Span;
			const bool bBlackout;
			const ATSAVDMXFixture* Source = nullptr;
			bool bMaster = false, bCellDimmer = false, bEmitters = false, bRGB = false;
			uint8 Buffer[512]{};
			bool Claimed[512]{};

			FArtFrame(const FDMXNormalizedAttributeValueMap& InValues, const FChart& InRanges, int32 InSpan, bool bDark)
				: Values(InValues), Ranges(InRanges), Span(InSpan), bBlackout(bDark) {}

			void Detect(FName K, bool bCell)
			{
				if (K==TEXT("dimmer")) (bCell ? bCellDimmer : bMaster) = true;
				if (Emitter(K)) bEmitters = true;
				if (K==TEXT("red") || K==TEXT("green") || K==TEXT("blue")) bRGB = true;
			}

			float Read(FName K, float Default = 0) const
			{
				if (const float* V = Values.Map.Find(FDMXAttributeName(K))) return *V;
				// Prefer the canonical live sample over older raw attributes.
				FName Alias;
				if (K==TEXT("red")) Alias=TEXT("ColorAdd_R");
				else if (K==TEXT("green")) Alias=TEXT("ColorAdd_G");
				else if (K==TEXT("blue")) Alias=TEXT("ColorAdd_B");
				else if (K==TEXT("dimmer")) Alias=TEXT("Intensity");
				if (!Alias.IsNone())
					if (const float* V = Values.Map.Find(FDMXAttributeName(Alias))) return *V;
				return Default;
			}

			double Resolve(FName K, const FIntPoint* Cell) const
			{
				const bool bEmits = Emitter(K);
				if (bBlackout && (bEmits || K==TEXT("shutter") || K==TEXT("strobe") || K==TEXT("dimmer"))) return 0;
				const double Gate = Read(TEXT("shutter"),1);
				const double Master = Read(TEXT("dimmer")) * Gate;
				const double CellValue = Cell ? Read(ATSAVDMXFixture::MatrixAttributeKey(*Cell,K),1) : 1;
				if (K==TEXT("dimmer")) return Cell && bMaster ? CellValue : Master*CellValue;
				if (bEmits)
				{
					double Value = Read(K) * CellValue;
					const FName Filter = Opposite(K);
					if (!Filter.IsNone()) Value *= 1.-Read(Filter);
					// A three-channel RGB PAR has no physical dimmer.
					if (!bMaster && !(Cell && bCellDimmer)) Value *= Master;
					return Value;
				}
				if (K==TEXT("cyan") || K==TEXT("magenta") || K==TEXT("yellow"))
					return bRGB ? Read(K) : 1.-Read(Opposite(K),1)*(1.-Read(K));
				if (K==TEXT("shutter"))
				{
					const double Strobe = Read(TEXT("strobe"));
					if (!(Gate>0)) return 0;
					if (Strobe>0 && Ranges.Strobe.Low!=Ranges.Strobe.High) return Ranges.Strobe.Map(Strobe);
					return Ranges.Open.Low;
				}
				if (K==TEXT("iris")) return Ranges.Iris.Map(Read(K,1));
				if (K==TEXT("gobo"))
				{
					const float Position=Read(K);
					// A custom slot is specified in real coarse bytes, even for a narrow
					// stock wheel. Never expand the other values into spin or reset ranges.
					if (Source && Source->FindCustomGobo(Position))
						return FMath::RoundToInt(Position*255.f)/255.;
					const double Stock=Ranges.Gobo.Map(Position);
					if (Source && Source->FindCustomGobo(float(Stock)))
					{
						// A replaced byte can no longer represent an unassigned stock preset.
						const int32 Low=FMath::RoundToInt(FMath::Min(Ranges.Gobo.Low,Ranges.Gobo.High)*255.);
						const int32 High=FMath::RoundToInt(FMath::Max(Ranges.Gobo.Low,Ranges.Gobo.High)*255.);
						const int32 Center=FMath::RoundToInt(Stock*255.);
						for(int32 D=1;D<=High-Low;++D)
							for(int32 Byte:{Center-D,Center+D})
								if (Byte>=Low && Byte<=High && !Source->FindCustomGobo(Byte/255.f)) return Byte/255.;
					}
					return Stock;
				}
				if (K==TEXT("prism")) return Ranges.Prism.Map(Read(K));
				if (K==TEXT("colorwheel")) return Ranges.Color.Map(Read(K));
				if (K==TEXT("prismrotation")) return Ranges.PrismIndex.Map(Read(K));
				if (K==TEXT("goborotation") || K==TEXT("gobospin"))
				{
					const double Spin = Read(TEXT("gobospin"),.5f);
					return !FMath::IsNearlyEqual(Spin,.5) && Ranges.Spin.Low!=Ranges.Spin.High
						? Ranges.Spin.Map(Spin) : Ranges.Index.Map(Read(TEXT("goborotation")));
				}
				static const TSet<FName> Direct = {
					TEXT("pan"),TEXT("tilt"),TEXT("zoom"),TEXT("focus"),TEXT("frost"),TEXT("cto"),
					TEXT("bladetop"),TEXT("bladebottom"),TEXT("bladeleft"),TEXT("bladeright"),TEXT("strobe")
				};
				// Never pass arbitrary programmer, reset, lamp, macro, mode or
				// service values from a saved show through to a physical fixture.
				return Direct.Contains(K) ? Read(K) : 0;
			}

			bool Put(int32 Channel, int32 Width, bool bLSB, double Value, FString& Error, int32 Fine = 0)
			{
				if (Width<1 || Width>4 || Channel<1 || Channel>Span-Width+1 ||
					(Fine!=0 && (Fine<1 || Fine>Span || Width!=1 || Fine==Channel)))
				{
					Error=FString::Printf(TEXT("Channel %d is outside the fixture footprint or has an unsupported width."),Channel);
					return false;
				}
				if (!FMath::IsFinite(Value))
				{
					Error=FString::Printf(TEXT("Invalid numeric value on channel %d."),Channel);
					return false;
				}
				const int32 N = Fine ? 2 : Width;
				const uint64 Maximum = (1ULL << (8*N))-1;
				const uint64 Raw = static_cast<uint64>(FMath::RoundToInt64(FMath::Clamp(Value,0.,1.)*Maximum));
				for (int32 I=0;I<N;++I)
				{
					const int32 Offset = Fine && I==1 ? Fine-1 : Channel-1+I;
					if (Claimed[Offset])
					{
						Error=FString::Printf(TEXT("Two functions share channel %d in this mode."),Offset+1);
						return false;
					}
					Claimed[Offset]=true;
					Buffer[Offset]=static_cast<uint8>(Raw >> (8*(bLSB ? I : N-I-1)));
				}
				return true;
			}
		};
	}

	FString CatalogWarning(const FTSAVDMXFixtureDefinition& Definition)
	{
		if (Definition.bUsesInvalidProfileFallback) return TEXT("Invalid source profile. Replace it before output.");
		if (Definition.bReviewPatch || Definition.GDTFModeName==TEXT("TSAV Safe 9 Channel"))
			return TEXT("Verify patch and mode.");
		// Only use the packaged review when its definition, mode and footprint
		// still match. A missing or stale sheet must never authorize output.
		struct FNote { FString Mode, Reason; int32 Span; };
		static const TMap<FName,FNote> Notes=[]()
		{
			TMap<FName,FNote> Result;
			FString Text;
			if (!FFileHelper::LoadFileToString(Text,*(FPaths::RootDir()/TEXT("FixtureReview/Fixtures.csv")))) return Result;
			const FCsvParser Parser(MoveTemp(Text));
			const auto& Rows=Parser.GetRows();
			if (Rows.IsEmpty()) return Result;
			const int32 ReasonIndex=Rows[0].IndexOfByPredicate([](const TCHAR* Name){return FCString::Strcmp(Name,TEXT("OutputIssue"))==0;});
			if (ReasonIndex<8) return Result;
			for (int32 I=1;I<Rows.Num();++I)
			{
				const auto& Row=Rows[I];
				if (!Row.IsValidIndex(ReasonIndex) || !*Row[ReasonIndex]) continue;
				Result.Add(FName(Row[1]),FNote{FString(Row[4]),FString(Row[ReasonIndex]),FCString::Atoi(Row[7])});
			}
			return Result;
		}();
		const auto* Note=Notes.Find(Definition.DefinitionId);
		return Note && Note->Mode==Definition.GDTFModeName && Note->Span==Definition.ChannelSpan ? Note->Reason : FString();
	}

	FString ProfileProblem(const FTSAVDMXFixtureDefinition& Definition, const UDMXEntityFixturePatch* Patch)
	{
		const auto* Mode=Patch ? Patch->GetActiveMode() : nullptr;
		if (!Mode) return TEXT("No active DMX mode.");
		if (!Definition.IsLightOption()) return TEXT("Non-light profile.");
		if (Definition.bUsesInvalidProfileFallback) return TEXT("Invalid source profile. Replace it before output.");
		if (Definition.bReviewPatch || Definition.GDTFModeName==TEXT("TSAV Safe 9 Channel") ||
			Mode->ModeName==TEXT("TSAV Safe 9 Channel")) return TEXT("Verify patch and mode.");
		if (!Mode->ModeName.Equals(Definition.GDTFModeName,ESearchCase::IgnoreCase))
			return FString::Printf(TEXT("Catalog mode %s differs from active mode %s."),*Definition.GDTFModeName,*Mode->ModeName);
		const int32 Width=Patch->GetChannelSpan();
		if (Definition.ChannelSpan!=Width || Width!=Mode->ChannelSpan)
			return FString::Printf(TEXT("Footprint mismatch. Catalog %d ch, patch %d ch, active mode %d ch. Verify the profile before output."),
				Definition.ChannelSpan,Width,Mode->ChannelSpan);
		return {};
	}

	FString PreviewReason(const FTSAVDMXFixtureDefinition& Definition, ATSAVDMXFixture& Fixture)
	{
		FString Reason=ProfileProblem(Definition,Fixture.GetFixturePatch());
		if (!Reason.IsEmpty()) return Reason;
		TArray<uint8> Bytes;
		Bytes.SetNumZeroed(512);
		if (!Write(Fixture,Bytes,false,Reason) || !Write(Fixture,Bytes,true,Reason)) return Reason;
		return {};
	}

	bool Write(ATSAVDMXFixture& Fixture, TArray<uint8>& Slots, bool bBlackout, FString& Error)
	{
		using namespace Private;
		Error.Reset();
		const auto Fail = [&Error](const TCHAR* Reason) { Error=Reason; return false; };
		auto* Patch=Fixture.GetFixturePatch();
		const FDMXFixtureMode* Mode=Patch ? Patch->GetActiveMode() : nullptr;
		if (!Mode) return Fail(TEXT("This fixture needs a DMX patch and an active mode."));
		const int32 Start=Patch->GetStartingChannel(), Span=Mode->ChannelSpan;
		if (Slots.Num()!=512) return Fail(TEXT("The output buffer must contain exactly 512 channels."));
		if (Start<1 || Span<1 || Span>512 || Start>513-Span || Patch->GetChannelSpan()!=Span)
		{
			Error=FString::Printf(TEXT("U%d.%03d, patch %d ch, active mode %d ch. Check that the widths match and fit one universe."),
				Patch->GetUniverseID(),Start,Patch->GetChannelSpan(),Span);
			return false;
		}
		const auto& Matrix=Mode->FixtureMatrixConfig;
		if (Mode->bFixtureMatrixEnabled && (Fixture.GetMatrixDimensions()==FIntPoint::ZeroValue || Matrix.CellAttributes.IsEmpty()))
			return Fail(TEXT("The active matrix has invalid dimensions or no cell channels."));
		const auto Live=Fixture.GetLiveDMXValues();
		FArtFrame Frame(Live,Chart(Fixture.FixtureDefinitionId,Mode->ModeName),Span,bBlackout);
		if (!Fixture.CustomGobos.IsEmpty()) Frame.Source=&Fixture;
		TArray<FName,TInlineAllocator<48>> Keys;
		TMap<FName,int32> FineChannels;
		for (const auto& Fn : Mode->Functions)
		{
			const FName Name = Fn.Attribute.Name;
			FString Base = Name.ToString();
			if (Base.RemoveFromEnd(TEXT("_Fine1")))
			{
				if (Fn.GetNumChannels()!=1 || Fn.Channel<1 || Fn.Channel>Span || FineChannels.Contains(FName(*Base)))
					return Fail(TEXT("Invalid split fine channel. Choose a different DMX mode."));
				FineChannels.Add(FName(*Base),Fn.Channel);
				Keys.Add(NAME_None);
				continue;
			}
			const FName K=Key(Name);
			Keys.Add(K);
			Frame.Detect(K,false);
		}
		if (Mode->bFixtureMatrixEnabled)
			for (const auto& Cell : Matrix.CellAttributes) Frame.Detect(Key(Cell.Attribute.Name),true);
		if (!Frame.bMaster && !Frame.bCellDimmer && !Frame.bEmitters)
			return Fail(TEXT("No supported dimmer or LED channels. Choose a lighting mode with intensity or color mixing."));

		for (int32 I=0;I<Keys.Num();++I)
		{
			const auto& Fn = Mode->Functions[I];
			if (Keys[I].IsNone()) continue;
			int32 Fine=0;
			FineChannels.RemoveAndCopyValue(Fn.Attribute.Name,Fine);
			if (!Frame.Put(Fn.Channel,Fn.GetNumChannels(),Fn.bUseLSBMode,Frame.Resolve(Keys[I],nullptr),Error,Fine)) return false;
		}
		if (!FineChannels.IsEmpty()) return Fail(TEXT("Missing coarse channel for a split DMX attribute."));
		if (Mode->bFixtureMatrixEnabled)
		{
			// Use Unreal's permutation of the cells, including serpentine rows.
			TMap<FDMXAttributeName,int32> Addresses;
			for (int32 Y=0;Y<Matrix.YCells;++Y) for (int32 X=0;X<Matrix.XCells;++X)
			{
				const FIntPoint XY(X,Y);
				Addresses.Reset();
				if (!Patch->GetMatrixCellChannelsRelative(XY,Addresses) || Addresses.Num()!=Matrix.CellAttributes.Num())
					return Fail(TEXT("Unresolved matrix distribution. Repatch the fixture before connecting."));
				for (const auto& Cell : Matrix.CellAttributes)
				{
					const int32 Channel=Addresses.FindRef(Cell.Attribute);
					if (!Frame.Put(Channel,Cell.GetNumChannels(),Cell.bUseLSBMode,Frame.Resolve(Key(Cell.Attribute.Name),&XY),Error)) return false;
				}
			}
		}
		FMemory::Memcpy(Slots.GetData()+Start-1,Frame.Buffer,Span);
		return true;
	}

	bool SelfTest(FString& Error)
	{
		using namespace Private;
		Error.Reset();
		FDMXNormalizedAttributeValueMap Values;
		Values.Map.Add(FDMXAttributeName(TEXT("Dimmer")),.5f);
		Values.Map.Add(FDMXAttributeName(TEXT("Red")),.25f);
		Values.Map.Add(FDMXAttributeName(TEXT("ColorAdd_R")),1.f);
		Values.Map.Add(FDMXAttributeName(TEXT("Pan")),.75f);
		Values.Map.Add(FDMXAttributeName(TEXT("Control1")),1.f);
		const FIntPoint XY(1,2);
		Values.Map.Add(FDMXAttributeName(ATSAVDMXFixture::MatrixAttributeKey(XY,TEXT("Red"))),.5f);
		const FChart& Stock=Chart(TEXT("Chauvet_Professional_Maverick_Force_1_Spot_31_05_2023_1"),TEXT("32ch"));
		FArtFrame Light(Values,Stock,512,false), Dark(Values,Stock,512,true);
		const FName Red=Key(TEXT("ColorAdd_R_2"));
		if (Light.Resolve(Red,nullptr)!=.125 || Light.Resolve(Red,&XY)!=.0625 || Light.Resolve(TEXT("Control1"),nullptr)!=0 ||
			Dark.Resolve(TEXT("pan"),nullptr)!=.75 || Dark.Resolve(Red,&XY)!=0 || Dark.Resolve(TEXT("dimmer"),nullptr)!=0 ||
			Dark.Resolve(TEXT("shutter"),nullptr)!=0 || Dark.Resolve(TEXT("cyan"),nullptr)!=.75)
		{
			Error=TEXT("Art-Net attribute, virtual dimmer, matrix or blackout mapping failed."); return false;
		}
		bool bOK=Light.Put(1,2,false,.5,Error) && Light.Put(3,2,true,.5,Error) &&
			Light.Put(5,3,false,1,Error) && Light.Put(8,4,true,1,Error) &&
			Light.Put(12,1,false,.5,Error,512) && Light.Put(13,1,false,Light.Resolve(TEXT("shutter"),nullptr),Error) &&
			Light.Put(14,1,false,Light.Resolve(TEXT("iris"),nullptr),Error);
		const uint8 Expected[]={128,0,0,128,255,255,255,255,255,255,255,128,4,0};
		FString ExpectedError;
		if (!bOK || FMemory::Memcmp(Expected,Light.Buffer,sizeof(Expected))!=0 || Light.Buffer[511]!=0 ||
			Light.Put(1,1,false,0,ExpectedError) || Light.Put(512,2,false,0,ExpectedError))
		{
			if (Error.IsEmpty()) Error=TEXT("Art-Net byte order or optical ranges failed. Check ShowFixtures/OutputRanges.json.");
			return false;
		}
		return true;
	}
}
