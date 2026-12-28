// Copyright TSAV. All Rights Reserved.
#pragma once

#include "Scene/TSAVBackdrop.h"
#include "Cable/TSAVCabinetPatch.h"

namespace TSAVPixelMap
{
	// Links belong to physical cabinets, never to source-pixel coordinates.
	// A zero request means automatic. Display contains the resolved preview;
	// copying that preview over the requests would accidentally pin auto runs.
	struct FRouting
	{
		FTSAVBackdropSpec& Wall;
		TArray<FIntPoint> Display;
		TArray<int32> Active;
		TMap<int32,int32> Count;
		FString Error, Notice;
		int32 Port=1;
		const int64 Pixels;
		const TSAVNovaStar::FProcessor* Processor=&TSAVNovaStar::Processors[0];

		explicit FRouting(FTSAVBackdropSpec& InDraft)
			: Wall(InDraft), Pixels(int64(InDraft.PanelResolutionX)*InDraft.PanelResolutionY)
		{
			if (Pixels>Processor->PixelsPerPort)
				if (const auto* Large=TSAVNovaStar::FindProcessor(TEXT("CX40 Pro"))) Processor=Large;
			// Match ATSAVLEDWall::UpdatePanelLinks. Audience mirroring applies
			// to the view and hand-drawn paths, not the saved automatic order.
			for (int32 Y=0;Y<Wall.Rows;++Y)
			{
				const bool Reverse=Y%2 && Wall.LinkPattern==ETSAVLEDLinkPattern::RowsSerpentine;
				for (int32 X=0;X<Wall.Columns;++X)
				{
					const int32 I=Y*Wall.Columns+(Reverse?Wall.Columns-1-X:X);
					if (Enabled(I)) Active.Add(I);
				}
			}
			Update();
		}

		int32 Cell(int32 X,int32 Y) const
		{
			if (X<0 || Y<0 || X>=Wall.Columns || Y>=Wall.Rows) return INDEX_NONE;
			return Y*Wall.Columns+(Wall.bAudienceOrder?X:Wall.Columns-1-X);
		}
		bool Enabled(int32 I) const
		{
			return I>=0 && I<Wall.Columns*Wall.Rows && (!Wall.PanelEdgeStyles.IsValidIndex(I) ||
				Wall.PanelEdgeStyles[I]!=ETSAVLEDPanelEdgeStyle::Disabled);
		}
		int32 Capacity() const
		{
			return Pixels>0 ? int32(FMath::Min<int64>(4096,Processor->PixelsPerPort/Pixels)) : 0;
		}
		void Update()
		{
			if (bDirty) ApplyTouches();
			TArray<FIntPoint> Requests;
			Requests.Reserve(Active.Num());
			for (const int32 I:Active)
				Requests.Add(Wall.CabinetDataLinks.IsValidIndex(I)?Wall.CabinetDataLinks[I]:FIntPoint::ZeroValue);

			TArray<TSAVCabinetPatch::FStep> Steps;
			Error=TSAVCabinetPatch::Plan(*Processor,Processor->PixelsPerPort,Pixels,Requests,Steps);
			Count.Reset();
			Display.Init(FIntPoint::ZeroValue,Wall.Columns*Wall.Rows);
			if (Error.IsEmpty())
			{
				for (const auto& Step:Steps)
					Display[Active[Step.Index]]=FIntPoint(Step.Port,++Count.FindOrAdd(Step.Port));
			}
			else
			{
				// Keep an invalid preview inspectable while dragging. Never
				// display a partial plan as though all requests were accepted.
				for (int32 J=0;J<Active.Num();++J)
				{
					Display[Active[J]]=Requests[J];
					if (Requests[J].X>0) ++Count.FindOrAdd(Requests[J].X);
				}
			}
		}

		void BeginStroke(bool bErase)
		{
			CancelStroke();
			Notice.Reset();
			Before=Wall.CabinetDataLinks;
			if (!bErase && (Port<1 || Port>4096))
			{
				Notice=TEXT("Choose a port from 1 to 4096.");
				return;
			}
			StrokePort=bErase ? 0 : Port;
			Visit.Init(0,Wall.Columns*Wall.Rows);
			Visited=0;
		}
		void Touch(int32 I)
		{
			if (!Visit.IsValidIndex(I) || !Enabled(I) || Visit[I]) return;
			if (!StrokePort && (!Before.IsValidIndex(I) || Before[I]==FIntPoint::ZeroValue)) return;
			Visit[I]=++Visited;
			bDirty=true;
		}
		void EndStroke()
		{
			if (Visit.IsEmpty()) return;
			if (Visited)
			{
				if (bDirty) ApplyTouches();
				AcceptOrRestore();
			}
			Visit.Reset();
			Before.Reset();
		}
		void CancelStroke()
		{
			if (Visit.IsEmpty()) return;
			Visit.Reset();
			bDirty=false;
			Wall.CabinetDataLinks=MoveTemp(Before);
			Update();
		}
		void Clear(bool All)
		{
			CancelStroke();
			Notice.Reset();
			auto& Links=Wall.CabinetDataLinks;
			for (auto& Pin:Links)
				if (All || Pin.X==Port) Pin=FIntPoint::ZeroValue;
			if (!Links.ContainsByPredicate([](FIntPoint Pin){return Pin!=FIntPoint::ZeroValue;})) Links.Reset();
			Update();
		}

		void Snake(bool Vertical,bool Reverse)
		{
			CancelStroke();
			Notice.Reset();
			const int32 PerPort=Capacity();
			if (!PerPort || Port<1 || Port>4096 || Active.IsEmpty())
			{
				Notice=TEXT("Check the starting port and cabinet pixel count before routing.");
				return;
			}
			// Fill from the chosen output, respecting card and unit limits as
			// well as the per-port limit. The shared planner verifies the result.
			const int32 PerCard=Processor->PortsPerCard>0 ? Processor->PortsPerCard : Processor->Ports;
			const int64 CardLimit=Processor->PixelsPerCard>0 ? Processor->PixelsPerCard : Processor->TotalPixels;
			const int32 A=Vertical?Wall.Rows:Wall.Columns;
			const int32 B=Vertical?Wall.Columns:Wall.Rows;
			TArray<FIntPoint> Next;
			Next.Init(FIntPoint::ZeroValue,Wall.Columns*Wall.Rows);
			int32 Output=Port, Position=0;
			int64 UnitPixels=0, CardPixels=0;
			for (int32 J=0;J<B;++J)
				for (int32 K=0;K<A;++K)
				{
					const int32 L=((J%2!=0)!=Reverse)?A-1-K:K;
					const int32 I=Vertical?Cell(J,L):Cell(L,J);
					if (!Enabled(I)) continue;
					while (Position>=PerPort || UnitPixels+Pixels>Processor->TotalPixels || CardPixels+Pixels>CardLimit)
					{
						if (Output>=4096)
						{
							Notice=TEXT("The path would run past port 4096. Choose an earlier starting port.");
							return;
						}
						if (Output%Processor->Ports==0) UnitPixels=CardPixels=0;
						else if ((Output%Processor->Ports)%PerCard==0) CardPixels=0;
						++Output;
						Position=0;
					}
					Next[I]=FIntPoint(Output,++Position);
					UnitPixels+=Pixels;
					CardPixels+=Pixels;
				}
			Before=MoveTemp(Wall.CabinetDataLinks);
			Wall.CabinetDataLinks=MoveTemp(Next);
			AcceptOrRestore();
			Before.Reset();
		}
#if !UE_BUILD_SHIPPING
		static bool Review();
#endif

	private:
		TArray<FIntPoint> Before;
		TArray<int32> Visit;
		int32 StrokePort=0, Visited=0;
		bool bDirty=false;

		void ApplyTouches()
		{
			// Work from the pre-drag links on every mouse sample. A second
			// visit, a pause, or crossing a just-wired row cannot append twice.
			bDirty=false;
			auto& Links=Wall.CabinetDataLinks;
			Links.Init(FIntPoint::ZeroValue,Visit.Num());
			TArray<int32> Untouched;
			TSet<int32> Changed;
			if (StrokePort) Changed.Add(StrokePort);
			for (const int32 I:Active)
			{
				if (!Before.IsValidIndex(I) || Before[I]==FIntPoint::ZeroValue) continue;
				if (Visit[I]) Changed.Add(Before[I].X);
				else
				{
					Links[I]=Before[I];
					Untouched.Add(I);
				}
			}
			Untouched.Sort([this](int32 A,int32 B){return Before[A].Y<Before[B].Y;});
			TMap<int32,int32> Tail;
			for (const int32 I:Untouched)
				if (Changed.Contains(Links[I].X)) Links[I].Y=++Tail.FindOrAdd(Links[I].X);
			if (StrokePort)
			{
				const int32 Offset=Tail.FindRef(StrokePort);
				for (const int32 I:Active)
					if (Visit[I]) Links[I]=FIntPoint(StrokePort,Offset+Visit[I]);
			}
			else if (Untouched.IsEmpty()) Links.Reset();
		}
		void AcceptOrRestore()
		{
			Update();
			if (Error.IsEmpty()) return;
			Notice=FString(TEXT("Wiring unchanged. "))+Error;
			Wall.CabinetDataLinks=MoveTemp(Before);
			Update();
		}
	};

#if !UE_BUILD_SHIPPING
	inline bool FRouting::Review()
	{
		FTSAVBackdropSpec Test;
		Test.Resize(4,2);
		Test.bAudienceOrder=false;
		Test.PanelEdgeStyles.Init(ETSAVLEDPanelEdgeStyle::Square,8);
		Test.PanelEdgeStyles[2]=ETSAVLEDPanelEdgeStyle::Disabled;
		FRouting R(Test);
		const auto& Pins=Test.CabinetDataLinks;
		if (!Pins.IsEmpty() || R.Active.Num()!=7 || R.Cell(0,0)!=3 || R.Cell(3,1)!=4 ||
			R.Display[2]!=FIntPoint::ZeroValue || R.Display[7]!=FIntPoint(1,4)) return false;
		R.Port=3;
		R.BeginStroke(false);
		for (int32 I:{3,2,1,0,1,-1,8}) R.Touch(I);
		R.Update();
		if (R.Display[3]!=FIntPoint(3,1) || R.Display[1]!=FIntPoint(3,2) ||
			R.Display[0]!=FIntPoint(3,3) || R.Count.FindRef(3)!=3) return false;
		R.EndStroke();
		R.BeginStroke(false);
		R.Touch(0);
		R.Update();
		R.Touch(3);
		R.Touch(0);
		R.EndStroke();
		if (Pins.Num()!=8 || Pins[1]!=FIntPoint(3,1) || Pins[0]!=FIntPoint(3,2) ||
			Pins[3]!=FIntPoint(3,3) || Pins[2]!=FIntPoint::ZeroValue) return false;
		R.Port=2;
		R.BeginStroke(false);
		R.Touch(0);
		R.Touch(7);
		R.EndStroke();
		if (Pins[3]!=FIntPoint(3,2) || Pins[7]!=FIntPoint(2,2) || R.Count.FindRef(1)!=3) return false;
		R.BeginStroke(true);
		R.Touch(0);
		R.EndStroke();
		if (Pins[0]!=FIntPoint::ZeroValue || Pins[7]!=FIntPoint(2,1)) return false;
		R.Clear(false);
		if (R.Count.Contains(2) || R.Count.FindRef(3)!=2) return false;
		R.Snake(true,true);
		if (Pins[7]!=FIntPoint(2,1) || Pins[3]!=FIntPoint(2,2) ||
			Pins[6]!=FIntPoint(2,3) || Pins[2]!=FIntPoint::ZeroValue) return false;
		R.Snake(false,false);
		if (Pins[3]!=FIntPoint(2,1) || Pins[4]!=FIntPoint(2,4)) return false;
		R.Clear(true);
		R.BeginStroke(false);
		R.Touch(1);
		R.Update();
		R.CancelStroke();
		if (!Pins.IsEmpty() || !R.Error.IsEmpty()) return false;

		// 512 squared allows two cabinets per 650k port.
		Test.PanelResolutionX=Test.PanelResolutionY=512;
		FRouting Small(Test);
		Small.Snake(false,false);
		if (!Small.Error.IsEmpty() || Pins.Num()!=8 || Pins[0]!=FIntPoint(2,1)) return false;
		const auto Valid=Pins;
		Small.BeginStroke(false);
		Small.Touch(0);
		Small.Update();
		if (Small.Error.IsEmpty()) return false;
		Small.EndStroke();
		if (!Small.Error.IsEmpty() || Small.Notice.IsEmpty() || Pins!=Valid) return false;
		Small.Port=4096;
		Small.Snake(false,true);
		if (Small.Notice.IsEmpty() || Pins!=Valid) return false;

		// 5G ports can saturate a processor before its last port.
		Test.Resize(5,3);
		Test.PanelEdgeStyles.Reset();
		Test.CabinetDataLinks.Reset();
		Test.PanelResolutionX=Test.PanelResolutionY=1024;
		FRouting Big(Test);
		Big.Snake(false,true);
		return Big.Error.IsEmpty() && Big.Notice.IsEmpty() && Big.Count.Contains(7) && !Big.Count.Contains(5);
	}
#endif
}
