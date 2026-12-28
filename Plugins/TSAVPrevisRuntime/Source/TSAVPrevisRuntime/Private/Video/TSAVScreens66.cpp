// Copyright TSAV. All Rights Reserved.
#include "Video/TSAVScreens66.h"
#include "Cable/TSAVCabinetPatch.h"
#include "Cable/TSAVCableData.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Misc/App.h"
#include "Misc/Crc.h"
#include "MediaSource.h"
#include "Misc/Paths.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "TSAVLEDWall.h"
#include "TSAVVideoSwitcher.h"
#include "UI/TSAVDialogStyle.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#if !UE_BUILD_SHIPPING
#include "Engine/TextureRenderTarget2D.h"
#include "Slate/WidgetRenderer.h"
#include "TextureResource.h"
#endif

namespace TSAVScreens66
{
	enum EPlate
	{
		Identity, Ports, Cabinets, Orientation, Bars, Crosshatch, Safe, Checker, Fine,
		Steps, Ramp, RGBRamp, Shadows, Highlights, White, Grey, Black, Red, Green, Blue,
		Cyan, Magenta, Yellow, Count
	};
	static constexpr const TCHAR* Names[] = {
		TEXT("Screen ID + route"), TEXT("LED port map"), TEXT("Cabinet IDs"), TEXT("Orientation"),
		TEXT("Color bars"), TEXT("Alignment grid"), TEXT("5 / 10% safe areas"), TEXT("Checkerboard"),
		TEXT("Fine lines"), TEXT("Grayscale steps"), TEXT("Grayscale ramp"), TEXT("RGB ramps"),
		TEXT("Shadow detail"), TEXT("Highlight detail"), TEXT("White"), TEXT("50% gray"), TEXT("Black"),
		TEXT("Red"), TEXT("Green"), TEXT("Blue"), TEXT("Cyan"), TEXT("Magenta"), TEXT("Yellow")
	};
	static_assert(UE_ARRAY_COUNT(Names) == Count);
	static bool LEDOnly(int32 Kind) { return Kind==Ports || Kind==Cabinets; }
	static const FColor Ink(8,15,25), Paper(245,249,255), Mint(94,255,185), Gold(255,211,88);
	static FColor Hue(int32 N)
	{
		static const FColor Colors[] = { {35,151,224}, {238,105,45}, {24,168,119}, {151,102,231},
			{225,72,128}, {16,158,177}, {218,159,32}, {90,119,221}, {161,173,32}, {197,85,213} };
		return Colors[(N-1)%UE_ARRAY_COUNT(Colors)];
	}
	static FString Name(AActor* Actor)
	{
		auto* Tag=IsValid(Actor)?Actor->FindComponentByClass<UTSAVSceneObjectComponent>():nullptr;
		return Tag && !Tag->DisplayName.IsEmpty() ? Tag->DisplayName.ToString() : GetNameSafe(Actor);
	}
	static FString Route(ATSAVMediaSurfaceActor* Screen)
	{
		if (!Screen->bUseVideoSwitcher) return Screen->MediaSource ? TEXT("Local media") : TEXT("No source");
		auto* Switcher=Screen->GetVideoSwitcher();
		const bool bDirect=ATSAVVideoSwitcher::IsConfidenceBus(Screen->VideoBusName);
		if (bDirect && IsValid(Switcher))
		{
			const auto Id=Switcher->GetBusInputId(Screen->VideoBusName);
			if (Switcher->Inputs.ContainsByPredicate([Id](const auto& Item){return Item.InputId==Id && Item.NotesOwnerId.IsValid();}))
				return TEXT("Direct / Private notes");
		}
		return (bDirect?FString(TEXT("Direct")):Screen->VideoBusName.ToString())+TEXT(" / ")+(IsValid(Switcher)
			? Switcher->GetBusInputLabel(Screen->VideoBusName).ToString() : FString(TEXT("Offline")));
	}
	static TMap<FString,TSAVWire::Obj> SavedPlans(UWorld* World)
	{
		using namespace TSAVWire;
		TMap<FString,Obj> Result;
		auto* Game=World?World->GetGameInstance():nullptr;
		auto* Doc=Game?Game->GetSubsystem<UTSAVProjectSubsystem>():nullptr;
		Obj Body;
		if (Doc && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Doc->PlanJson),Body))
			for (auto& Item:List(Child(Child(Body,TEXT("state")),TEXT("cable")),TEXT("runs")))
			{
				auto Run=AsObj(Item);
				if (auto Plan=Child(Run,TEXT("wallPlan"))) Result.Add(Text(Run,TEXT("ledWall")),Plan);
			}
		return Result;
	}

	// Reuse the same tile traversal, saved transport and physical port budgets as the cable generator.
	struct FMap
	{
		int32 Cols=0, Rows=0, Limit=0, TilePixels=0, PerUnit=1;
		FString Description, Error;
		struct FCell { int32 X, Y, Port, Position, Column; };
		TArray<FCell> Cells;
		TArray<int32> Outputs;
		TMap<int32,int32> Loads;
		FString PortName(int32 P) const
		{
			return FString::Printf(TEXT("U%d P%02d"),1+(P-1)/PerUnit,1+(P-1)%PerUnit);
		}
		void Build(ATSAVLEDWall* Wall, const TSAVWire::Obj& Info)
		{
			using namespace TSAVNovaStar;
			if (!Wall) { Error=TEXT("Select an LED wall to see its cabinet patch."); return; }
			Cols=Wall->Columns;
			Rows=Wall->Rows;
			if (Cols<1 || Rows<1 || Wall->PanelLinks.IsEmpty()) { Error=TEXT("No active cabinets."); return; }
			const auto Size=Wall->GetEffectivePanelResolution();
			const int64 Pixels=int64(Size.X)*Size.Y;
			const auto* Model=Info ? FindProcessor(TSAVWire::Text(Info,TEXT("model"))) :
				Pixels>Processors[0].PixelsPerPort ? FindProcessor(TEXT("CX40 Pro")) : &Processors[0];
			const bool Optical=TSAVWire::Text(Info,TEXT("mode"))==TEXT("fiber");
			const auto* Fiber=Optical?FindExtender(TSAVWire::Text(Info,TEXT("extender"))):nullptr;
			if (!Model || (Optical && (!Fiber || !Compatible(*Model,*Fiber))) || (!Optical && RequiresFiber(*Model)))
			{
				Error=TEXT("Check processor and transport in the wall cable plan."); return;
			}
			PerUnit=Model->Ports;
			Limit=PortLimit(*Model,Fiber);
			double UserLimit=0;
			if (Info && Info->TryGetNumberField(TEXT("limit"),UserLimit) && UserLimit>=1 && UserLimit<Limit)
				Limit=int32(UserLimit);
			TArray<FIntPoint> Pins;
			bool bCustom=false;
			for (const auto& Tile:Wall->PanelLinks)
			{
				const int32 I=Tile.GridPosition.Y*Cols+Tile.GridPosition.X;
				const FIntPoint Pin=Wall->CabinetDataLinks.IsValidIndex(I)?Wall->CabinetDataLinks[I]:FIntPoint::ZeroValue;
				Pins.Add(Pin);
				bCustom|=Pin!=FIntPoint::ZeroValue;
			}
			TArray<TSAVCabinetPatch::FStep> Links;
			Error=TSAVCabinetPatch::Plan(*Model,Limit,Pixels,Pins,Links);
			if (!Error.IsEmpty()) return;
			TilePixels=int32(Pixels);
			for (const auto& Link:Links)
			{
				const FIntPoint At=Wall->PanelLinks[Link.Index].GridPosition;
				int32& Load=Loads.FindOrAdd(Link.Port);
				if (!Load) Outputs.Add(Link.Port);
				Cells.Add({Wall->bAudienceOrder?At.X:Cols-1-At.X,At.Y,Link.Port,++Load,At.X});
			}
			Description=FString::Printf(TEXT("%s%s   /   %d x %d   /   %d ports   /   %s"),Info?TEXT(""):TEXT("Auto "),Model->Model,
				Cols,Rows,Outputs.Num(),bCustom?TEXT("Custom patch"):
				Wall->LinkPattern==ETSAVLEDLinkPattern::RowsSerpentine?TEXT("Snake"):TEXT("Rows"));
		}
	};

	// Integer raster so the preview, physical surface and exported PNG use identical pixels.
	struct FRaster
	{
		int32 W=0,H=0;
		TArray<FColor> Data;

		void Fill(int32 L,int32 T,int32 R,int32 B,FColor C)
		{
			L=FMath::Max(0,L); T=FMath::Max(0,T);
			R=FMath::Min(W,R); B=FMath::Min(H,B);
			for (int32 Y=T; Y<B; ++Y)
				for (int32 X=L; X<R; ++X) Data[Y*W+X]=C;
		}
		void Box(int32 X,int32 Y,int32 R,int32 B,int32 D,FColor C)
		{
			Fill(X,Y,R,Y+D,C); Fill(X,B-D,R,B,C); Fill(X,Y,X+D,B,C); Fill(R-D,Y,R,B,C);
		}
		void Line(int32 X,int32 Y,int32 R,int32 B,int32 D,FColor C)
		{
			const int32 StepsN=FMath::Max(1,FMath::Max(FMath::Abs(R-X),FMath::Abs(B-Y)));
			for (int32 I=0;I<=StepsN;++I)
			{
				const int32 U=X+(R-X)*I/StepsN, V=Y+(B-Y)*I/StepsN;
				Fill(U-D,V-D,U+D+1,V+D+1,C);
			}
		}
		// A small fixed pixel alphabet keeps labels sharp even on low-resolution cabinets.
		void Print(FString S,int32 X,int32 Y,int32 MaxW,int32 MaxH,FColor C=Paper)
		{
			static constexpr TCHAR Chars[]=TEXT("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -./:#_+?");
			static constexpr uint8 Glyphs[][7]={
				{14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{15,16,16,16,16,16,15},
				{30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
				{15,16,16,23,17,17,15},{17,17,17,31,17,17,17},{31,4,4,4,4,4,31},
				{7,2,2,2,2,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
				{17,27,21,21,17,17,17},{17,25,21,21,19,17,17},{14,17,17,17,17,17,14},
				{30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
				{15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
				{17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
				{17,17,10,4,4,4,4},{31,1,2,4,8,16,31},{14,17,19,21,25,17,14},
				{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},{30,1,1,14,1,1,30},{2,6,10,18,31,2,2},
				{31,16,16,30,1,1,30},{14,16,16,30,17,17,14},{31,1,2,4,8,8,8},
				{14,17,17,14,17,17,14},{14,17,17,15,1,1,14},{},{0,0,0,31},{0,0,0,0,0,6,6},
				{1,1,2,4,8,16,16},{0,6,6,0,6,6},{10,10,31,10,31,10,10},{0,0,0,0,0,0,31},
				{0,4,4,31,4,4,0},{14,17,1,2,4,0,4}
			};
			static_assert(UE_ARRAY_COUNT(Chars)==UE_ARRAY_COUNT(Glyphs)+1);
			if (MaxW<5 || MaxH<7 || S.IsEmpty()) return;
			S=S.Left((MaxW+1)/6).ToUpper();
			const int32 Scale=FMath::Min(MaxW/(6*S.Len()-1),MaxH/7);
			X-=(6*S.Len()-1)*Scale/2; Y-=7*Scale/2;
			for (TCHAR Ch:S)
			{
				const TCHAR* Found=FCString::Strchr(Chars,Ch);
				const auto& G=Glyphs[Found?int32(Found-Chars):int32(UE_ARRAY_COUNT(Glyphs))-1];
				for (int32 Row=0;Row<7;++Row)
					for (int32 Col=0;Col<5;++Col)
						if ((G[Row]>>(4-Col))&1) Fill(X+Col*Scale,Y+Row*Scale,X+(Col+1)*Scale,Y+(Row+1)*Scale,C);
				X+=6*Scale;
			}
		}

		void Map(const FMap& Patch,int32 Solo,bool bIDs)
		{
			const int32 Dx=W/Patch.Cols,Dy=H/Patch.Rows;
			const int32 D=FMath::Max(1,FMath::Min(Dx,Dy)/36);
			for (const auto& Cell:Patch.Cells)
			{
				const int32 X=Cell.X*Dx,Y=Cell.Y*Dy;
				const auto C=Hue(Cell.Port);
				const bool bDim=Solo!=0 && Solo!=Cell.Port;
				Fill(X+D,Y+D,X+Dx-D,Y+Dy-D,bDim?FColor(21,28,38):FColor(C.R/2,C.G/2,C.B/2));
				if (!bDim) Fill(X+D,Y+D,X+Dx-D,Y+Dy/9,C);
			}
			const FMap::FCell* Prev=nullptr;
			for (const auto& Cell:Patch.Cells)
			{
				if (Solo && Solo!=Cell.Port) continue;
				const int32 X=Cell.X*Dx+Dx/2,Y=Cell.Y*Dy+Dy/2;
				if (!bIDs && Prev && Prev->Port==Cell.Port)
				{
					const int32 A=Prev->X*Dx+Dx/2,B=Prev->Y*Dy+Dy/2;
					Line(A,B,X,Y,D,Paper);
					const int32 U=(A+X)/2,V=(B+Y)/2;
					const double S=4.*D/FMath::Max(1,FMath::Max(FMath::Abs(X-A),FMath::Abs(Y-B)));
					const int32 TX=FMath::RoundToInt(S*(X-A)),TY=FMath::RoundToInt(S*(Y-B));
					Line(U+TX,V+TY,U-TX-TY,V-TY+TX,D,Paper);
					Line(U+TX,V+TY,U-TX+TY,V-TY-TX,D,Paper);
				}
				Prev=&Cell;
			}
			for (const auto& Cell:Patch.Cells)
			{
				if (Solo && Solo!=Cell.Port) continue;
				const int32 X=Cell.X*Dx+Dx/2,Y=Cell.Y*Dy+Dy/2;
				const bool bStart=Cell.Position==1;
				Fill(X-3*D,Y-3*D,X+3*D+1,Y+3*D+1,bStart?Gold:Ink);
				if (!bStart) Fill(X-D,Y-D,X+D+1,Y+D+1,Paper);
				const FString Head=bIDs?FString::Printf(TEXT("R%d C%d"),Cell.Y+1,Cell.Column+1):Patch.PortName(Cell.Port);
				Print(Head,X,Y-Dy/5,Dx-4*D,Dy/4);
				const FString Number=bIDs ? Patch.PortName(Cell.Port) : FString::Printf(TEXT("#%02d"),Cell.Position);
				Print(Number,X,Y+Dy/4,Dx-4*D,Dy/4,bStart?Gold:Paper);
			}
		}

		void Draw(ATSAVMediaSurfaceActor* Target,int32 Id,int32 Kind,const FMap& Patch,int32 Solo=0,int32 MaxEdge=1920)
		{
			const auto Native=Target->GetSurfaceResolutionPixels();
			const double Scale=FMath::Min(1.,double(MaxEdge)/FMath::Max(Native.X,Native.Y));
			W=FMath::Max(1,FMath::RoundToInt(Native.X*Scale));
			H=FMath::Max(1,FMath::RoundToInt(Native.Y*Scale));
			if (LEDOnly(Kind))
			{
				// Keep cabinet edges exact, including wide and irregular walls.
				W=Patch.Cols*FMath::Clamp(W/Patch.Cols,48,256);
				H=Patch.Rows*FMath::Clamp(H/Patch.Rows,40,256);
			}
			Data.Init(Ink,W*H);
			const int32 D=FMath::Max(1,FMath::Min(W,H)/220);
			if (LEDOnly(Kind)) Map(Patch,Solo,Kind==Cabinets);
			else if (Kind==Identity)
			{
				const auto Color=Hue(Id);
				Box(0,0,W,H,3*D,Color);
				Fill(0,0,W,H/8,Color);
				Print(FString::Printf(TEXT("SCREEN  %02d"),Id),W/2,H/16,W*9/10,H/14,Ink);
				Print(Name(Target),W/2,H/3,W*9/10,H/5);
				Print(Route(Target),W/2,H*56/100,W*9/10,H/8,Mint);
				Print(FString::Printf(TEXT("%d X %d"),Native.X,Native.Y),W/2,3*H/4,W*9/10,H/12);
				Print(TEXT("L"),W/12,H*87/100,W/10,H/9,Gold);
				Print(TEXT("R"),W*11/12,H*87/100,W/10,H/9,Gold);
				if (Target->bUseCanvasMapping)
					Print(FString::Printf(TEXT("CANVAS  %d / %d"),Target->CanvasPosition.X,Target->CanvasPosition.Y),
						W/2,H*9/10,W*2/3,H/18,Target->IsCanvasMappingValid()?Paper:Gold);
			}
			else if (Kind==Orientation)
			{
				const TCHAR* Corners[]={TEXT("TL"),TEXT("TR"),TEXT("BL"),TEXT("BR")};
				for (int32 I=0;I<4;++I)
				{
					const int32 X=(I%2)*W/2,Y=(I/2)*H/2;
					Fill(X,Y,X+(W+1)/2,Y+(H+1)/2,Hue(I+1));
					Print(Corners[I],X+W/4,Y+H/4,W/3,H/5,Ink);
				}
				Fill(0,H*43/100,W,H*57/100,Ink);
				Print(TEXT("LEFT   /   RIGHT"),W/2,H/2,W*9/10,H/12);
			}
			else if (Kind==Crosshatch || Kind==Safe)
			{
				for (int32 I=1;I<20;++I)
				{
					Fill(I*W/20,0,I*W/20+D,H,FColor(45,62,80));
					Fill(0,I*H/20,W,I*H/20+D,FColor(45,62,80));
				}
				Box(0,0,W,H,D*2,Paper);
				Fill(W/2-D,0,W/2+D,H,Paper); Fill(0,H/2-D,W,H/2+D,Paper);
				if (Kind==Safe)
				{
					Box(W/20,H/20,W-W/20,H-H/20,D*2,Gold);
					Box(W/10,H/10,W-W/10,H-H/10,D*2,Mint);
					Print(TEXT("5  /  ACTION"),W/4,H/13,W/3,H/32,Gold);
					Print(TEXT("10  /  TITLE"),W/4,H/7,W/3,H/22,Mint);
				}
				else for (int32 I=0;I<4096;++I)
				{
					const float A=I*PI/2048.f;
					const int32 Radius=FMath::Min(W,H)*2/5;
					const int32 X=W/2+FMath::RoundToInt(Radius*FMath::Cos(A));
					const int32 Y=H/2+FMath::RoundToInt(Radius*FMath::Sin(A));
					Fill(X-D,Y-D,X+D+1,Y+D+1,Mint);
				}
			}
			else if (Kind==Checker || Kind==Fine)
			{
				const int32 Pitch=FMath::Max(1,FMath::Min(W,H)/12);
				for (int32 Y=0;Y<H;++Y)
					for (int32 X=0;X<W;++X)
					{
						const int32 Index=Kind==Checker?X/Pitch+Y/Pitch:(X<W/2?X:Y)/(1+Y*4/H);
						Data[Y*W+X]=(Index&1)?FColor::White:FColor::Black;
					}
			}
			else if (Kind>=Steps && Kind<=Highlights)
			{
				for (int32 X=0;X<W;++X)
				{
					const int32 Value=Kind==Steps ? 17*(X*16/W) : Kind==Shadows ? X*16/W :
						Kind==Highlights ? 240+X*16/W : X*255/FMath::Max(1,W-1);
					if (Kind==RGBRamp)
					{
						Fill(X,0,X+1,H/3,FColor(Value,0,0));
						Fill(X,H/3,X+1,H*2/3,FColor(0,Value,0));
						Fill(X,H*2/3,X+1,H,FColor(0,0,Value));
					}
					else Fill(X,0,X+1,H,FColor(Value,Value,Value));
				}
			}
			else
			{
				static const FColor Solids[]={FColor::White,FColor(128,128,128),FColor::Black,
					FColor(255,0,0),FColor(0,255,0),FColor(0,0,255),FColor(0,255,255),FColor(255,0,255),FColor(255,255,0)};
				if (Kind==Bars)
				{
					const int32 Order[]={White,Yellow,Cyan,Green,Magenta,Red,Blue,Black};
					for (int32 I=0;I<8;++I)
					{
						Fill(I*W/8,0,(I+1)*W/8,H*4/5,Solids[Order[I]-White]);
						const int32 V=I*255/7;
						Fill(I*W/8,H*4/5,(I+1)*W/8,H,FColor(V,V,V));
					}
				}
				else Fill(0,0,W,H,Solids[Kind-White]);
			}
		}
		UTexture2D* Texture() const
		{
			const TConstArrayView64<uint8> Bytes(reinterpret_cast<const uint8*>(Data.GetData()),int64(Data.Num())*sizeof(FColor));
			auto* Result=UTexture2D::CreateTransient(W,H,PF_B8G8R8A8,NAME_None,Bytes);
			if (!Result) return nullptr;
			Result->SRGB=true;
			Result->Filter=TF_Nearest;
			Result->NeverStream=true;
			Result->UpdateResource();
			return Result;
		}
		bool Save(const FString& File)
		{
			return FImageUtils::SaveImageByExtension(*File,FImageView(Data.GetData(),W,H));
		}
	};

	static TArray<ATSAVMediaSurfaceActor*> DisplaysInRoom(UWorld* World)
	{
		TArray<ATSAVMediaSurfaceActor*> Screens;
		for (TActorIterator<ATSAVMediaSurfaceActor> It(World);It;++It)
			if (It->FindComponentByClass<UTSAVSceneObjectComponent>()) Screens.Add(*It);
		Screens.StableSort([](const ATSAVMediaSurfaceActor& A,const ATSAVMediaSurfaceActor& B)
		{
			if (A.IsA<ATSAVLEDWall>()!=B.IsA<ATSAVLEDWall>()) return A.IsA<ATSAVLEDWall>();
			const auto* First=A.FindComponentByClass<UTSAVSceneObjectComponent>();
			const auto* Second=B.FindComponentByClass<UTSAVSceneObjectComponent>();
			const int32 Order=First->DisplayName.ToString().Compare(Second->DisplayName.ToString());
			return Order ? Order<0 : First->ObjectId.ToString()<Second->ObjectId.ToString();
		});
		return Screens;
	}

	int32 ShowAll(UWorld* World,bool bPortMap)
	{
		if (!World) return 0;
		auto* Game=World->GetGameInstance();
		auto* Command=Game?Game->GetSubsystem<UTSAVCommandSubsystem>():nullptr;
		if (Command && Command->ShowLocked()) return 0;
		const auto Screens=DisplaysInRoom(World);
		const auto Plans=SavedPlans(World);
		int32 Shown=0;
		for (int32 I=0;I<Screens.Num();++I)
		{
			auto* Screen=Screens[I];
			if (Screen->FindComponentByClass<UTSAVSceneObjectComponent>()->bLocked) continue;
			FMap Patch;
			if (bPortMap)
			{
				Patch.Build(Cast<ATSAVLEDWall>(Screen),Plans.FindRef(TSAVWire::Key(Screen)));
				if (!Patch.Error.IsEmpty()) continue;
			}
			FRaster Plate;
			Plate.Draw(Screen,I+1,bPortMap?Ports:Identity,Patch,0,Screens.Num()>12?960:1920);
			if (auto* Texture=Plate.Texture())
			{
				Screen->SetDiagnosticTexture(Texture);
				++Shown;
			}
		}
		return Shown;
	}

	void Restore(UWorld* World)
	{
		if (World)
			for (TActorIterator<ATSAVMediaSurfaceActor> It(World);It;++It)
				if (It->HasDiagnosticTexture()) It->SetDiagnosticTexture(nullptr);
	}

	struct FPreview
	{
		TStrongObjectPtr<UTexture2D> Image;
		FSlateBrush Brush;
		void Set(const FRaster& Raster)
		{
			Image.Reset(Raster.Texture());
			Brush.SetResourceObject(Image.Get());
			Brush.DrawAs=ESlateBrushDrawType::Image;
			Brush.ImageSize=FVector2D(Raster.W,Raster.H);
		}
	};

	struct FDisplay
	{
		TWeakObjectPtr<ATSAVMediaSurfaceActor> Screen;
		FMap Patch;
		FPreview Thumbnail;
	};

	static TSharedRef<STextBlock> Caption(const FString& S,FLinearColor Tint=TSAVDialog::Label,int32 Size=10)
	{
		return SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",Size)).ColorAndOpacity(Tint)
			.Text(FText::FromString(S)).ToolTipText(FText::FromString(S)).OverflowPolicy(ETextOverflowPolicy::Ellipsis);
	}

	class SDesk final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SDesk) {}
			SLATE_ARGUMENT(ATSAVVideoSwitcher*, Router)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args)
		{
			Router=Args._Router;
			auto* World=Router->GetWorld();
			const auto Plans=SavedPlans(World);
			const auto Screens=DisplaysInRoom(World);
			if (Screens.IsEmpty())
			{
				ChildSlot[SNew(SBox).WidthOverride(310)[Caption(TEXT("Add an LED wall or display to begin."))]];
				return;
			}

			auto WallStrip=SNew(SScrollBox);
			for (auto* Screen:Screens)
			{
				const int32 Index=Displays.Add(MakeShared<FDisplay>());
				auto& View=*Displays[Index];
				View.Screen=Screen;
				auto Tile=SNew(SVerticalBox);
				auto* Wall=Cast<ATSAVLEDWall>(Screen);
				View.Patch.Build(Wall,Plans.FindRef(TSAVWire::Key(Screen)));
				Tile->AddSlot().AutoHeight()[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",10))
					.ColorAndOpacity(TSAVDialog::Label).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
					.Text_Lambda([this,Index]{
						auto* S=Displays[Index]->Screen.Get();
						return FText::FromString(FString::Printf(TEXT("%02d   %s%s"),Index+1,
							S && S->HasDiagnosticTexture()?TEXT("[TEST] "):TEXT(""),*Name(S)));
					})];
				Tile->AddSlot().AutoHeight().Padding(0,2,0,0)[Caption(Route(Screen),TSAVDialog::Muted,9)];
				if (Wall && View.Patch.Error.IsEmpty())
				{
					FRaster Mini;
					Mini.Draw(Screen,Index+1,Ports,View.Patch,0,360);
					View.Thumbnail.Set(Mini);
					Tile->AddSlot().AutoHeight().Padding(0,6,0,0)[SNew(SBox).HeightOverride(68)
						[SNew(SScaleBox).Stretch(EStretch::ScaleToFit)[SNew(SImage).Image(&View.Thumbnail.Brush)]]];
					Tile->AddSlot().AutoHeight().Padding(0,4,0,0)[Caption(FString::Printf(TEXT("%d cabinets   /   %d ports"),
						View.Patch.Cells.Num(),View.Patch.Outputs.Num()),TSAVDialog::Accent,9)];
				}
				else if (Wall) Tile->AddSlot().AutoHeight()[Caption(View.Patch.Error,TSAVDialog::WarmAccent,9)];
				WallStrip->AddSlot().Padding(0,0,4,5)[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle())
					.ButtonColorAndOpacity_Lambda([this,Index]{return Active==Index?TSAVDialog::Action:TSAVDialog::RowFill;})
					.ContentPadding(8).OnClicked_Lambda([this,Index]{
						Active=Index; Solo=0;
						if (LEDOnly(Kind) && !Cast<ATSAVLEDWall>(Displays[Index]->Screen.Get())) Kind=Identity;
						Refresh(); return FReply::Handled();
					})[Tile]];
			}
			auto Presets=SNew(SScrollBox);
			for (int32 I=0;I<Count;++I)
			{
				if (I==Identity || I==Bars || I==Steps || I==White)
					Presets->AddSlot().Padding(0,I?10:0,0,6)[Caption(I==Identity?TEXT("ROUTING"):I==Bars?
						TEXT("GEOMETRY + COLOR"):I==Steps?TEXT("LEVELS"):TEXT("SOLIDS"),TSAVDialog::Muted,9)];
				Presets->AddSlot().Padding(0,0,4,3)[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle())
					.ButtonColorAndOpacity_Lambda([this,I]{return I==Kind?TSAVDialog::Action:TSAVDialog::Surface;})
					.ContentPadding(FMargin(8,6)).OnClicked_Lambda([this,I]{
						Kind=I; Solo=0;
						if (LEDOnly(Kind) && !Cast<ATSAVLEDWall>(Displays[Active]->Screen.Get())) Active=0;
						Refresh(); return FReply::Handled();
					})[Caption(Names[I])]];
			}

			auto Main=SNew(SVerticalBox);
			Main->AddSlot().AutoHeight()[SAssignNew(Title,STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",13))
				.ColorAndOpacity(TSAVDialog::Label).OverflowPolicy(ETextOverflowPolicy::Ellipsis)];
			Main->AddSlot().AutoHeight().Padding(0,4,0,7)[SAssignNew(Detail,STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular",10))
				.ColorAndOpacity(TSAVDialog::Accent).AutoWrapText(true)];
			Main->AddSlot().FillHeight(1)[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(FLinearColor::Black).Padding(2)
				[SNew(SScaleBox).Stretch(EStretch::ScaleToFit)[SAssignNew(Image,SImage)]]];
			Main->AddSlot().AutoHeight().Padding(0,7,0,0)[SAssignNew(Selector,SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth()[Key(TEXT("<"),[this]{Step(-1);})]
				+SHorizontalBox::Slot().FillWidth(1).Padding(7,0).VAlign(VAlign_Center)[SAssignNew(PortLabel,STextBlock)
					.Font(FCoreStyle::GetDefaultFontStyle("Bold",9)).ColorAndOpacity(TSAVDialog::Accent)]
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,5,0)[Key(TEXT(">"),[this]{Step(1);})]
				+SHorizontalBox::Slot().AutoWidth()[Key(TEXT("All ports"),[this]{Solo=0;Refresh();})]];
			Main->AddSlot().AutoHeight().Padding(0,8,0,8)[SAssignNew(Hint,STextBlock).AutoWrapText(true)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular",10)).ColorAndOpacity(TSAVDialog::Muted)];
			Main->AddSlot().AutoHeight()[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(1)[Key(TEXT("Show here"),[this]{Show(false);},TSAVDialog::Action)]
				+SHorizontalBox::Slot().FillWidth(1).Padding(5,0)[Key(TEXT("Show on all"),[this]{Show(true);},TSAVDialog::Action)]
				+SHorizontalBox::Slot().FillWidth(1)[Key(TEXT("Save PNG"),[this]{Save();})]];
			Main->AddSlot().AutoHeight().Padding(0,5,0,0)[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,5,0)[Key(TEXT("Restore here"),[this]{
					if (auto* Screen=Displays[Active]->Screen.Get()) Screen->SetDiagnosticTexture(nullptr);
					Status(TEXT("Display returned to its current source."));
				})]
				+SHorizontalBox::Slot().FillWidth(1)[Key(TEXT("Restore all"),[this]{
					if (Router.IsValid()) Restore(Router->GetWorld());
					Status(TEXT("All displays returned to their current sources."));
				})]];
			Main->AddSlot().AutoHeight().Padding(0,6,0,0)[SAssignNew(Feedback,STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular",9)).ColorAndOpacity(TSAVDialog::WarmAccent)
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)];
			ChildSlot[SNew(SBox).WidthOverride(924).HeightOverride(506)
				[SNew(SBorder).Padding(14).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
					.BorderBackgroundColor(TSAVDialog::Chrome)[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().FillWidth(.24f)
							[SNew(SVerticalBox)
								+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,6)[Caption(TEXT("ROOM DISPLAYS"),TSAVDialog::Muted,9)]
								+SVerticalBox::Slot().FillHeight(1)[WallStrip]]
						+SHorizontalBox::Slot().FillWidth(.55f).Padding(14,0)[Main]
						+SHorizontalBox::Slot().FillWidth(.21f)[Presets]]]];
			Refresh();
		}

#if !UE_BUILD_SHIPPING
		bool InspectPorts()
		{
			if (Displays.IsEmpty() || Displays[0]->Patch.Cells.IsEmpty()) return false;
			Kind=Ports;
			Refresh();
			Step(1);
			if (Solo!=Displays[0]->Patch.Outputs[0]) return false;
			Solo=0;
			Refresh();
			return !Current.Data.IsEmpty();
		}
#endif
	private:
		TWeakObjectPtr<ATSAVVideoSwitcher> Router;
		TArray<TSharedPtr<FDisplay>> Displays;
		FPreview Preview;
		FRaster Current;
		TSharedPtr<STextBlock> Title,Detail,PortLabel,Hint,Feedback;
		TSharedPtr<SHorizontalBox> Selector;
		TSharedPtr<SImage> Image;
		int32 Active=0,Kind=Identity,Solo=0;
		TSharedRef<SButton> Key(const TCHAR* S,TFunction<void()> Fn,FLinearColor Tint=TSAVDialog::Surface)
		{
			return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ButtonColorAndOpacity(Tint)
				.ContentPadding(FMargin(8,6)).HAlign(HAlign_Center)
				.OnClicked_Lambda([Fn=MoveTemp(Fn)]{Fn();return FReply::Handled();})[Caption(S)];
		}
		void Status(const FString& S)
		{
			Feedback->SetText(FText::FromString(S));
			Feedback->SetToolTipText(FText::FromString(S));
		}
		void Step(int32 Direction)
		{
			const auto& Outputs=Displays[Active]->Patch.Outputs;
			const int32 N=Outputs.Num();
			const int32 I=Outputs.IndexOfByKey(Solo);
			if (N) Solo=Outputs[I==INDEX_NONE?(Direction>0?0:N-1):(I+Direction+N)%N];
			Refresh();
		}
		void Refresh()
		{
			const auto& View=*Displays[Active];
			auto* Target=View.Screen.Get();
			const auto& Patch=View.Patch;
			const bool bMap=LEDOnly(Kind);
			Image->SetImage(nullptr);
			Selector->SetVisibility(EVisibility::Collapsed);
			Current.Data.Reset();
			Title->SetText(FText::FromString(FString::Printf(TEXT("%02d   %s   /   %s"),Active+1,*Name(Target),Names[Kind])));
			if (!Target || (bMap && !Patch.Error.IsEmpty()))
			{
				Detail->SetText(FText::FromString(Target?Patch.Error:FString(TEXT("This display was removed."))));
				Hint->SetText(FText::GetEmpty());
				Status(TEXT("Select another display or pattern.")); return;
			}
			if (bMap)
			{
				Selector->SetVisibility(EVisibility::Visible);
				Detail->SetText(FText::FromString(Patch.Description));
				const int32 N=Patch.Loads.FindRef(Solo);
				PortLabel->SetText(FText::FromString(Solo?
					FString::Printf(TEXT("%s   /   %d tiles   /   %d of %d px"),*Patch.PortName(Solo),N,N*Patch.TilePixels,Patch.Limit):
					FString::Printf(TEXT("All ports   /   %d px per port"),Patch.Limit)));
				Hint->SetText(FText::FromString(Kind==Ports?
					TEXT("U = processor, P = output, # = cabinet in chain. Follow the arrows from gold. Use < or > to isolate a port. Show on all maps every wall with all ports."):
					TEXT("Row and column IDs match the cable plan. The second line gives the processor and port. Empty spaces are disabled cabinets.")));
			}
			else
			{
				const auto Size=Target->GetSurfaceResolutionPixels();
				Detail->SetText(FText::FromString(FString::Printf(TEXT("%d x %d   /   %s"),Size.X,Size.Y,*Route(Target))));
				Hint->SetText(FText::FromString(TEXT("Show the pattern on one display or all unlocked displays in this room. Screen IDs capture routing at the time of the test. Restore returns to the current feed.")));
			}
			Current.Draw(Target,Active+1,Kind,Patch,Solo);
			Preview.Set(Current);
			Image->SetImage(&Preview.Brush);
			Status(FString::Printf(TEXT("Preview   /   %d x %d PNG   /   Show here applies this test in the room."),Current.W,Current.H));
		}

		void Show(bool bAll)
		{
			if (!Router.IsValid()) { Status(TEXT("Reopen the video switcher.")); return; }
			auto* Game=Router->GetGameInstance();
			auto* Cmd=Game?Game->GetSubsystem<UTSAVCommandSubsystem>():nullptr;
			auto* RouterTag=Router->FindComponentByClass<UTSAVSceneObjectComponent>();
			if ((Cmd && Cmd->ShowLocked()) || (RouterTag && RouterTag->bLocked))
			{
				Status(TEXT("Show or switcher locked. Preview and restore remain available.")); return;
			}
			if (bAll && (Kind==Ports || Kind==Identity))
			{
				const int32 N=ShowAll(Router->GetWorld(),Kind==Ports);
				Status(FString::Printf(TEXT("%s   /   %d shown   /   Locked or invalid displays skipped."),Names[Kind],N));
				return;
			}
			int32 Shown=0,Skipped=0;
			// Share identical solids / geometry plates. Keep IDs and cabinet data specific to each screen.
			TMap<FIntPoint,UTexture2D*> Shared;
			for (int32 I=0;I<Displays.Num();++I)
			{
				if (!bAll && I!=Active) continue;
				const auto& View=*Displays[I];
				auto* Target=View.Screen.Get();
				if (bAll && LEDOnly(Kind) && !Cast<ATSAVLEDWall>(Target)) continue;
				auto* DestinationTag=Target?Target->FindComponentByClass<UTSAVSceneObjectComponent>():nullptr;
				if (!DestinationTag || DestinationTag->bLocked || (LEDOnly(Kind) && !View.Patch.Error.IsEmpty())) { ++Skipped; continue; }
				auto Size=Target->GetSurfaceResolutionPixels();
				auto* Texture=Shared.FindRef(Size);
				if (!Texture)
				{
					FRaster Result;
					Result.Draw(Target,I+1,Kind,View.Patch,bAll?0:Solo,bAll && Displays.Num()>12?960:1920);
					Texture=Result.Texture();
					if (!Texture) { ++Skipped; continue; }
					if (!LEDOnly(Kind) && Kind!=Identity) Shared.Add(Size,Texture);
				}
				Target->SetDiagnosticTexture(Texture);
				++Shown;
			}
			Status(FString::Printf(TEXT("%s   /   %d shown   /   %d skipped (locked or unavailable)"),Names[Kind],Shown,Skipped));
		}
		void Save()
		{
			if (Current.Data.IsEmpty()) { Status(TEXT("Select a valid preview first.")); return; }
			const FString Folder=UTSAVProjectSubsystem::GetProjectsDirectory()/TEXT("Test patterns");
			const FString File=Folder/FString::Printf(TEXT("Screen-%02d-%s-%s.png"),Active+1,
				*FString(Names[Kind]).Replace(TEXT("/"),TEXT("-")),*FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8));
			if (IFileManager::Get().MakeDirectory(*Folder,true) && Current.Save(File)) Status(TEXT("Saved   /   ")+File);
			else Status(TEXT("Could not save PNG to ")+Folder);
		}
	};

	TSharedRef<SWidget> Open(ATSAVVideoSwitcher* Router)
	{
		if (!IsValid(Router)) return Caption(TEXT("Reopen the switcher to select a display."));
		return SNew(SDesk).Router(Router);
	}

#if !UE_BUILD_SHIPPING
	bool Verify(ATSAVVideoSwitcher* Router,ATSAVMediaSurfaceActor* Monitor)
	{
		if (!Router || !Monitor) return false;
		// A temporary wall exercises real traversal, custom assignments, a gap and per-port isolation.
		UWorld* World=Router->GetWorld();
		FActorSpawnParameters Params;
		Params.ObjectFlags|=RF_Transient;
		Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		auto* Wall=World->SpawnActor<ATSAVLEDWall>(FVector::ZeroVector,FRotator::ZeroRotator,Params);
		if (!Wall) return false;
		auto Check=[&]{
			Wall->Columns=4; Wall->Rows=2;
			Wall->LinkPattern=ETSAVLEDLinkPattern::RowsSerpentine;
			Wall->bAudienceOrder=true;
			Wall->RebuildPanelLayout();
			if (Wall->PanelLinks.Num()!=8) return false;
			Wall->PanelLinks.RemoveAt(2);
			Wall->CabinetDataLinks.Init(FIntPoint::ZeroValue,8);
			Wall->CabinetDataLinks[0]=FIntPoint(3,2);
			Wall->CabinetDataLinks[1]=FIntPoint(3,1);
			FMap Patch;
			Patch.Build(Wall,nullptr);
			if (!Patch.Error.IsEmpty() || Patch.Cells.Num()!=7 || Patch.Loads.FindRef(3)!=2 ||
				Patch.Cells.Last().X!=0 || Patch.Cells.Last().Position!=2) return false;
			FRaster Plate;
			TSet<uint32> Checks;
			for (int32 I=0;I<Count;++I)
			{
				Plate.Draw(LEDOnly(I)?static_cast<ATSAVMediaSurfaceActor*>(Wall):Monitor,1,I,Patch,0,512);
				if (Plate.Data.Num()!=Plate.W*Plate.H || Plate.Data.IsEmpty()) return false;
				Checks.Add(FCrc::MemCrc32(Plate.Data.GetData(),Plate.Data.Num()*sizeof(FColor)));
			}
			if (Checks.Num()!=Count) return false;
			Plate.Draw(Wall,1,Ports,Patch,3,512);
			if (Plate.Data[(Plate.H/4)*Plate.W+Plate.W*5/8]!=Ink) return false;
			if (FApp::CanEverRender())
			{
				const auto Before=Monitor->CaptureTSAVState();
				auto* Test=Plate.Texture();
				if (!Test) return false;
				Monitor->SetDiagnosticTexture(Test);
				const bool Applied=Monitor->GetDisplayedVideoTexture()==Test && Monitor->CaptureTSAVState()==Before;
				Monitor->SetDiagnosticTexture(nullptr);
				if (!Applied || Monitor->GetDisplayedVideoTexture()==Test || Monitor->CaptureTSAVState()!=Before) return false;
			}
			return true;
		};
		const bool bOK=Check();
		Wall->Destroy();
		if (bOK && FApp::CanEverRender())
		{
			const auto Desk=SNew(SDesk).Router(Router);
			if (!Desk->InspectPorts()) return false;
			auto* Renderer=new FWidgetRenderer(true);
			auto* Target=Renderer->DrawWidget(Desk,FVector2D(924,506));
			TArray<FColor> Pixels;
			auto* Surface=Target?Target->GameThread_GetRenderTargetResource():nullptr;
			const bool bCaptured=Surface && Surface->ReadPixels(Pixels) && Pixels.Num()==924*506;
			BeginCleanup(Renderer);
			if (!bCaptured) return false;
			for (auto& C:Pixels) C.A=255;
			const auto File=FPaths::ProjectSavedDir()/TEXT("TSAVScreens66.png");
			if (!FImageUtils::SaveImageByExtension(*File,FImageView(Pixels.GetData(),924,506))) return false;
		}
		if (bOK) UE_LOG(LogTemp,Display,TEXT("TSAV_SCREEN_PATTERNS_PASS patterns=%d holes=1 custom=1"),Count);
		return bOK;
	}
#endif
}
