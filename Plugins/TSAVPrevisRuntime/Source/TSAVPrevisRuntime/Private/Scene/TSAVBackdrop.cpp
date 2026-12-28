// Copyright TSAV. All Rights Reserved.
#include "Scene/TSAVBackdrop.h"
#include "Scene/TSAVBackdropWall.h"
#include "TSAVLEDPanelDefinition.h"
#include "Core/TSAVUnits.h"

void FTSAVBackdropSpec::ApplyTo(ATSAVLEDWall& Wall) const
{
	ApplyShape(Wall);
	if (auto* StageWall=Cast<ATSAVBackdropWall>(&Wall)) StageWall->SetHeaderRig(HeaderRig);
	Wall.PanelDefinition=Definition.Get();
	Wall.bUsePanelDefinition=Definition.IsValid();
	Wall.PanelResolutionX=PanelResolutionX;
	Wall.PanelResolutionY=PanelResolutionY;
	Wall.bFlown=bFlown;
	Wall.bUseFantekTowers=bUseFantekTowers;
	Wall.bShowPanelSeams=bShowPanelSeams;
	Wall.EmissiveStrength=EmissiveStrength;
	Wall.PanelWatts=PanelWatts;
	Wall.PanelPowerFactor=PanelPowerFactor;
	Wall.CircuitVolts=CircuitVolts;
	Wall.PanelsPerCircuit=PanelsPerCircuit;
	Wall.bPanelPowerConfirmed=bPanelPowerConfirmed;
	Wall.LinkPattern=LinkPattern;
	Wall.SubpixelLayout=SubpixelLayout;
	Wall.SubpixelStrength=SubpixelStrength;
	Wall.bUseCanvasMapping=bUseCanvasMapping;
	// Stretch bypasses sampling but a later edit can resume the custom layout.
	const bool bKeepCanvas=bUseCanvasMapping || !CabinetPixelOffsets.IsEmpty() || CanvasPosition!=FIntPoint::ZeroValue;
	Wall.CanvasResolution=bKeepCanvas ? CanvasResolution : Resolution();
	Wall.CanvasPosition=CanvasPosition;
}

void FTSAVBackdropSpec::ReadFrom(const ATSAVLEDWall& Wall)
{
	ReadShape(Wall);
	if (const auto* StageWall=Cast<ATSAVBackdropWall>(&Wall)) HeaderRig=StageWall->GetHeaderRig();
	Definition=Wall.bUsePanelDefinition ? Wall.PanelDefinition.Get() : nullptr;
	const FIntPoint Pixels=Wall.GetEffectivePanelResolution();
	PanelResolutionX=Pixels.X;
	PanelResolutionY=Pixels.Y;
	bFlown=Wall.bFlown;
	bUseFantekTowers=Wall.bUseFantekTowers;
	bShowPanelSeams=Wall.bShowPanelSeams;
	EmissiveStrength=Wall.EmissiveStrength;
	PanelWatts=Wall.PanelWatts;
	PanelPowerFactor=Wall.PanelPowerFactor;
	CircuitVolts=Wall.CircuitVolts;
	PanelsPerCircuit=Wall.PanelsPerCircuit;
	bPanelPowerConfirmed=Wall.bPanelPowerConfirmed;
	LinkPattern=Wall.LinkPattern;
	SubpixelLayout=Wall.SubpixelLayout;
	SubpixelStrength=Wall.SubpixelStrength;
	bUseCanvasMapping=Wall.bUseCanvasMapping;
	CanvasResolution=Wall.CanvasResolution;
	CanvasPosition=Wall.CanvasPosition;
}

void FTSAVBackdropSpec::Resize(int32 InColumns,int32 InRows)
{
	InColumns=FMath::Clamp(InColumns,1,64);
	InRows=FMath::Clamp(InRows,1,64);
	if (InColumns==Columns && InRows==Rows) return;
	// Preserve edits by row and column, including holes. Extend a uniform curve
	// through new cabinets, but never repeat a custom bend or a cut-out.
	auto Remap=[&](auto& Cells)
	{
		if (Cells.IsEmpty()) return;
		auto Original=MoveTemp(Cells);
		Cells.SetNumZeroed(InColumns*InRows);
		for(int Y=0;Y<FMath::Min(InRows,Rows);++Y)
			for(int X=0;X<FMath::Min(InColumns,Columns);++X)
				if(Original.IsValidIndex(Y*Columns+X)) Cells[Y*InColumns+X]=Original[Y*Columns+X];
	};
	Remap(PanelEdgeStyles);
	Remap(PanelBends);
	Remap(CabinetDataLinks);
	Remap(CabinetPixelOffsets);
	if (!CabinetPixelOffsets.IsEmpty())
		for (int32 Y=0; Y<InRows; ++Y)
			for (int32 X=0; X<InColumns; ++X)
				if (X>=Columns || Y>=Rows)
				{
					// Keep existing samples fixed. New columns on a mirrored wall
					// occupy the extension instead of duplicating the old left edge.
					const int32 Start=Y<Rows?Columns:0;
					const int32 SourceX=bAudienceOrder?X:Start+InColumns-1-X;
					CabinetPixelOffsets[Y*InColumns+X]=FIntPoint(SourceX*PanelResolutionX,Y*PanelResolutionY);
				}
	if (!StylesBeforeBlank.IsEmpty())
	{
		auto Previous=MoveTemp(StylesBeforeBlank);
		for (const auto& Entry:Previous)
		{
			if (Columns<1 || Entry.Key<0) continue;
			const int32 X=Entry.Key%Columns, Y=Entry.Key/Columns;
			if (X<InColumns && Y<InRows && Y<Rows)
				StylesBeforeBlank.Add(Y*InColumns+X,Entry.Value);
		}
	}
	auto Extend=[](auto& Values, int32 Size)
	{
		if(Values.IsEmpty()) return;
		const auto First=Values[0];
		const bool bUniform=!Values.ContainsByPredicate([First](auto Value){return Value!=First;});
		const int32 Previous=Values.Num();
		Values.SetNumZeroed(Size);
		if (bUniform) for (int32 I=Previous;I<Size;++I) Values[I]=First;
	};
	Extend(ColumnSeamAnglesDegrees,InColumns-1);
	Extend(RowSeamAnglesDegrees,InRows-1);
	Extend(ColumnInternalCurveEnabled,InColumns);
	Extend(ColumnInternalCurveAngleADegrees,InColumns);
	Extend(ColumnInternalCurveAngleBDegrees,InColumns);
	RowIgnoreInternalColumnCurves.SetNumZeroed(InRows);
	Columns=InColumns;
	Rows=InRows;
}

void FTSAVBackdropSpec::Bend(float Angle,bool bSmooth)
{
	const float Step=FMath::GridSnap(FMath::Clamp(Angle,-90.f,90.f),.5f);
	const float A=bSmooth ? FMath::GridSnap(Step*.5f,.5f) : 0.f;
	ColumnSeamAnglesDegrees.Init(bSmooth ? 0.f : Step,Columns-1);
	ColumnInternalCurveEnabled.Init(bSmooth && Step!=0,Columns);
	ColumnInternalCurveAngleADegrees.Init(A,Columns);
	ColumnInternalCurveAngleBDegrees.Init(bSmooth ? Step-A : 0.f,Columns);
	RowIgnoreInternalColumnCurves.Reset();
	RowSeamAnglesDegrees.Reset();
	PanelBends.Reset();
}

bool FTSAVBackdropSpec::Validate(FString& Reason) const
{
	auto Fail=[&Reason](const TCHAR* Why){Reason=FString(TEXT("LED backdrop  |  "))+Why;return false;};
	auto Valid=[](float V,float Min,float Max){return FMath::IsFinite(V) && V>=Min && V<=Max;};
	if (Columns<1 || Columns>64 || Rows<1 || Rows>64)
		return Fail(TEXT("Use 1 to 64 columns and rows."));
	if (!Valid(PanelWidthCm,10,300) || !Valid(PanelHeightCm,10,300) || !Valid(WallDepthCm,1,100) ||
		!Valid(BorderCm,0,100) || !Valid(PanelGapCm,0,FMath::Min(PanelWidthCm,PanelHeightCm)) ||
		!FMath::IsFinite(RoundEdgeRadiusMeters) || RoundEdgeRadiusMeters<.5)
		return Fail(TEXT("Check cabinet dimensions, border, depth, gap and corner radius."));
	if (PanelResolutionX<1 || PanelResolutionX>8192 || PanelResolutionY<1 || PanelResolutionY>8192)
		return Fail(TEXT("Use 1 to 8,192 pixels on each cabinet axis."));
	if (bUseCanvasMapping && !PixelMapFits(Columns,Rows,FIntPoint(PanelResolutionX,PanelResolutionY),
		CanvasResolution,CanvasPosition,CabinetPixelOffsets,PanelEdgeStyles))
		return Fail(TEXT("Open the pixel map and move active cabinets inside the input canvas."));
	if ((bFlown && bUseFantekTowers) || !Valid(BottomCm,0,2000) || !Valid(SetbackCm,0,5000))
		return Fail(TEXT("Choose one support. Use a positive deck clearance and setback or enter zero."));
	if (Output!=TEXT("Aux 1") && Output!=TEXT("Aux 2") && Output!=TEXT("Program") && Output!=TEXT("Preview"))
		return Fail(TEXT("Choose a switcher output."));
	if (!Valid(PanelWatts,1,10000) || !Valid(PanelPowerFactor,.01f,1) || !Valid(CircuitVolts,1,1000) ||
		PanelsPerCircuit<1 || PanelsPerCircuit>4096 || !FMath::IsFinite(EmissiveStrength) || EmissiveStrength<0)
		return Fail(TEXT("Check power, circuit and brightness values in the full editor."));
	for (const auto* Angles : {&ColumnSeamAnglesDegrees,&RowSeamAnglesDegrees,&ColumnInternalCurveAngleADegrees,&ColumnInternalCurveAngleBDegrees})
		for (float A : *Angles)
			if (!Valid(A,-90,90)) return Fail(TEXT("Use angles between -90 and 90 degrees."));
	if (PanelBends.Num()>Columns*Rows)
		return Fail(TEXT("The cabinet bends exceed the grid size."));
	for (const auto& Bend:PanelBends)
		if (Bend.bEnabled)
			for (float A:{Bend.Yaw,Bend.Pitch,Bend.CurveA,Bend.CurveB})
				if (!Valid(A,-90,90) || !FMath::IsNearlyEqual(A,FMath::GridSnap(A,.5f),.0001f))
					return Fail(TEXT("Use cabinet angles in half-degree steps from -90 to 90."));
	return true;
}
