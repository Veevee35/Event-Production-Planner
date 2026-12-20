// Copyright TSAV. All Rights Reserved.
#include "TSAVDMXFixture.h"

#include "Components/SceneComponent.h"
#include "Math/RandomStream.h"

namespace TSAVLightMotion
{
	static FLinearColor ColorWave(const FTSAVLightMotion& Lane, FLinearColor Base, double Cycle, float Phase, float Depth)
	{
		using namespace TSAVColorWave;
		float Mix = 0.f;
		switch (Lane.Wave)
		{
			case Flick:       Mix = Phase < Lane.Width ? 1.f : 0.f; break;
			case DoubleFlick: Mix = FMath::Frac(Phase * 2.f) < Lane.Width ? 1.f : 0.f; break;
			case Decay:       Mix = Phase < Lane.Width ? 1.f - Phase / Lane.Width : 0.f; break;
			case Crossfade:   Mix = .5f - .5f * FMath::Cos(2.f * PI * Phase); break;
			case Steps:
			case Shuffle:
			{
				FLinearColor HSV = Base.LinearRGBToHSV();
				// Re-sampling the same beat must agree for the viewport, DMX output and scene replay.
				const int32 Beat = static_cast<int32>(FMath::Fmod(FMath::FloorToDouble(Cycle), 1048576.));
				const float Hue = Lane.Wave == Steps ? 60.f * FMath::FloorToFloat(Phase * 6.f) :
					360.f * FRandomStream(static_cast<int32>(HashCombine(Beat, 0x51af42u))).FRand();
				HSV.R = FMath::Fmod(HSV.R + Hue, 360.f);
				HSV.G = 1.f;
				HSV.B = FMath::Max(HSV.B, .01f);
				return FMath::Lerp(Base, HSV.HSVToLinearRGB(), Depth);
			}
			default: return Base;
		}
		return FMath::Lerp(Base, Lane.Accent, Depth * Mix);
	}

	static float Normalized(float Angle, float Offset, float Min, float Max, bool bInvert)
	{
		const float V = FMath::IsNearlyEqual(Min, Max) ? .5f : FMath::Clamp((Angle-Offset-Min)/(Max-Min),0.f,1.f);
		return bInvert ? 1.f - V : V;
	}
}

float ATSAVDMXFixture::AxisDegrees(float Value, bool bTilt) const
{
	const float Unit=FMath::Clamp(Value,0.f,1.f);
	// 50 is vertical, 45 tips nine degrees toward the local forward wall.
	if (bPerimeterMount) return bTilt ? (.5f-Unit)*180.f : (Unit-.5f)*360.f;
	return bTilt ? FMath::Lerp(TiltMinDegrees,TiltMaxDegrees,bInvertTilt ? 1.f-Unit : Unit)+TiltOffsetDegrees :
		FMath::Lerp(PanMinDegrees,PanMaxDegrees,bInvertPan ? 1.f-Unit : Unit)+PanOffsetDegrees;
}

float ATSAVDMXFixture::AxisValue(float Degrees, bool bTilt) const
{
	using namespace TSAVLightMotion;
	if (bPerimeterMount) return FMath::Clamp(bTilt ? .5f-Degrees/180.f : .5f+Degrees/360.f,0.f,1.f);
	if (bTilt && HasFixedFloorAim() && FMath::IsNearlyEqual(TiltMinDegrees,TiltMaxDegrees)) return PreviewTilt;
	return bTilt ? Normalized(Degrees,TiltOffsetDegrees,TiltMinDegrees,TiltMaxDegrees,bInvertTilt) :
		Normalized(Degrees,PanOffsetDegrees,PanMinDegrees,PanMaxDegrees,bInvertPan);
}

float ATSAVDMXFixture::GetPreviewChannel(FName Attribute) const
{
	if (Attribute == TEXT("Pan")) return AxisValue(TargetPanDegrees,false);
	if (Attribute == TEXT("Tilt")) return AxisValue(TargetTiltDegrees,true);
	if (Attribute == TEXT("Zoom")) return TargetZoom;
	if (Attribute == TEXT("Dimmer")) return TargetDimmer;
	if (Attribute == TEXT("Red")) return TargetColor.R;
	if (Attribute == TEXT("Green")) return TargetColor.G;
	if (Attribute == TEXT("Blue")) return TargetColor.B;
	if (Attribute == TEXT("GoboSpin")) return OpticsAttribute(Attribute, .5f);
	return OpticsAttribute(Attribute, Attribute == TEXT("Focus") || Attribute == TEXT("Iris") || Attribute == TEXT("Shutter") ? 1.f : 0.f);
}

void ATSAVDMXFixture::RestartMotion(int32 Lane, int32 Beat)
{
	if (!PreviewEffects.IsValidIndex(Lane) || Lane>=static_cast<int32>(ETSAVLightLane::Count)) return;
	const auto& Fx=PreviewEffects[Lane];
	const int32 Step=FMath::Max(0,Beat)%FMath::Clamp(Fx.ChaseCount,1,65535);
	MotionStart[Lane]=OpticsTime-double(Step)*FMath::Clamp(Fx.Seconds,60.f/2500.f,60.f);
}

void ATSAVDMXFixture::ModulatePreview(double Time)
{
	SampleMotion(Time,TargetPanDegrees,TargetTiltDegrees,TargetZoom,TargetDimmer,TargetColor,PreviewGoboOverride);
}

FDMXNormalizedAttributeValueMap ATSAVDMXFixture::GetLiveDMXValues() const
{
	FDMXNormalizedAttributeValueMap Out=GetAttributeValues();
	if (PreviewEffects.IsEmpty()) return Out;
	float Pan=TargetPanDegrees, Tilt=TargetTiltDegrees, Zoom=TargetZoom, Dimmer=TargetDimmer, Gobo=-1.f;
	FLinearColor Color=TargetColor;
	SampleMotion(OpticsTime,Pan,Tilt,Zoom,Dimmer,Color,Gobo);
	const float P=AxisValue(Pan,false);
	const float T=AxisValue(Tilt,true);
	for (auto& Pair:Out.Map)
	{
		const FName Name=Pair.Key.Name;
		const FName Key(*CanonicalizeAttribute(Name));
		if (Name==PanAttribute || Key==TEXT("pan")) Pair.Value=P;
		else if (Name==TiltAttribute || Key==TEXT("tilt")) Pair.Value=T;
		else if (Name==ZoomAttribute || Key==TEXT("zoom")) Pair.Value=Zoom;
		else if (Name==DimmerAttribute || Key==TEXT("dimmer")) Pair.Value=Dimmer;
		else if (Name==RedAttribute || Key==TEXT("red")) Pair.Value=Color.R;
		else if (Name==GreenAttribute || Key==TEXT("green")) Pair.Value=Color.G;
		else if (Name==BlueAttribute || Key==TEXT("blue")) Pair.Value=Color.B;
		else if (Gobo>=0.f && Key==TEXT("gobo")) Pair.Value=Gobo;
	}
	return Out;
}

// Both the viewport and the transmitter sample the same effect at the same time.
// Keep raw targets intact so a recalled scene never bakes in the current wave.
void ATSAVDMXFixture::SampleMotion(double Time, float& Pan, float& Tilt, float& Zoom, float& Dimmer, FLinearColor& Color, float& Gobo) const
{
	for (int32 Index=0; Index<FMath::Min(PreviewEffects.Num(),static_cast<int32>(ETSAVLightLane::Count)); ++Index)
	{
		const FTSAVLightMotion& Lane=PreviewEffects[Index];
		if (!Lane.Wave || !Lane.IsValidWave(Index) || !FMath::IsFinite(Lane.Depth) || !FMath::IsFinite(Lane.Phase) || !FMath::IsFinite(Lane.Seconds)) continue;
		const float Depth=FMath::Clamp(Lane.Depth,0.f,1.f);
		if (Depth<=0) continue;
		const double Elapsed=Time>=MotionStart[Index] ? Time-MotionStart[Index] : Time;
		const double Beat=Elapsed/FMath::Clamp(Lane.Seconds,60.f/2500.f,60.f)+1.e-9;
		if (Lane.ChaseCount>1 && Lane.ChaseCount<=65535 && Lane.ChaseIndex>=0 && Lane.ChaseIndex<Lane.ChaseCount &&
			static_cast<int32>(FMath::Fmod(FMath::FloorToDouble(Beat),double(Lane.ChaseCount)))!=Lane.ChaseIndex)
		{
			// Dimmer rests at the selected floor. Other attributes rest at the base look.
			if (Index==static_cast<int32>(ETSAVLightLane::Intensity)) Dimmer*=1.f-Depth;
			continue;
		}
		const double Cycle=Beat + FMath::Clamp(Lane.Phase,0.f,1.f);
		const float Phase=static_cast<float>(FMath::Frac(Cycle));
		if (Lane.Wave >= TSAVColorWave::Flick)
		{
			Color=TSAVLightMotion::ColorWave(Lane,Color,Cycle,Phase,Depth);
			continue;
		}
		float Value=Phase;
		switch (Lane.Wave)
		{
			case 1: Value=.5f+.5f*FMath::Sin(Phase*2.f*PI); break;
			case 2: Value=1.f-FMath::Abs(2.f*Phase-1.f); break;
			case 3: Value=Lane.ChaseCount>1 || Phase<.5f ? 1.f : 0.f; break;
			case 5: Value=1.f-Phase; break;
			default: break;
		}
		const float Offset=(Value-.5f)*Depth;
		switch (static_cast<ETSAVLightLane>(Index))
		{
			case ETSAVLightLane::Pan:
				Pan=AxisDegrees(AxisValue(Pan,false)+Offset,false);
				break;
			case ETSAVLightLane::Tilt:
				Tilt=AxisDegrees(AxisValue(Tilt,true)+Offset,true);
				break;
			case ETSAVLightLane::Zoom:
				Zoom=FMath::Clamp(Zoom+Offset,0.f,1.f);
				break;
			case ETSAVLightLane::Intensity:
				Dimmer *= 1.f-Depth*(1.f-Value);
				break;
			case ETSAVLightLane::Color:
			{
				// A binary pulse at 0 and 360 degrees would otherwise repeat the same color.
				if (Lane.Wave==3 && Value==0.f) break;
				FLinearColor HSV=Color.LinearRGBToHSV();
				HSV.R=FMath::Fmod(HSV.R+(Lane.Wave==3 ? 180.f : 360.f*Value),360.f);
				HSV.G=1.f;
				HSV.B=FMath::Max(HSV.B,.01f);
				Color=FMath::Lerp(Color,HSV.HSVToLinearRGB(),Depth);
				break;
			}
			case ETSAVLightLane::Gobo:
				Gobo=FMath::Lerp(OpticsAttribute(TEXT("Gobo"),0),Value,Depth);
				break;
			default: break;
		}
	}
}

bool ATSAVDMXFixture::SolvePreviewAim(const FVector& WorldTarget, float& OutPan, float& OutTilt, double& OutError, bool bDirectionOnly) const
{
	if (!ModelRoot || !LensRoot || WorldTarget.ContainsNaN()) return false;
	const double PanRange=bPerimeterMount ? 360. : PanMaxDegrees-PanMinDegrees;
	const double TiltRange=bPerimeterMount ? 180. : TiltMaxDegrees-TiltMinDegrees;
	if (FMath::IsNearlyZero(PanRange) && FMath::IsNearlyZero(TiltRange)) return false;

	// Evaluate the actual lens hierarchy without moving the fixture during the
	// search. Includes off-centre lenses, rotation of the hang and reversed axes.
	const FTransform Mount=ModelRoot->GetComponentTransform();
	const FTransform Lens=LensRoot->GetRelativeTransform();
	const FQuat PanRest=PanPivotRotation.Quaternion(), TiltRest=TiltPivotRotation.Quaternion();
	const FVector TiltAxis=FMath::Abs(BeamRotation.Vector().X)>.999 ? -FVector::RightVector : FVector::ForwardVector;
	const double StartPan=GetPreviewChannel(TEXT("Pan")), StartTilt=GetPreviewChannel(TEXT("Tilt"));
	auto ErrorAt = [&](double P, double T)
	{
		FQuat PanRotation,TiltRotation;
		FTransform Glass=Lens;
		if (bPerimeterMount)
		{
			FQuat Aim;
			PerimeterPose(AxisDegrees(P,false),AxisDegrees(T,true),PanRotation,TiltRotation,Aim);
			Glass.SetRotation(Aim);
			if (bFixedFloorAim) Glass.SetLocation(FloorLensCenter(Aim));
		}
		else
		{
			const double PanRad=FMath::DegreesToRadians(PanMinDegrees+PanOffsetDegrees+PanRange*(bInvertPan ? 1.-P : P));
			const double TiltRad=FMath::DegreesToRadians(TiltMinDegrees+TiltOffsetDegrees+TiltRange*(bInvertTilt ? 1.-T : T));
			PanRotation=PanRest*FQuat(FVector::UpVector,PanRad);
			TiltRotation=TiltRest*FQuat(TiltAxis,TiltRad);
		}
		const FTransform Pose=Glass*(FTransform(TiltRotation,TiltPivotOffset)*(FTransform(PanRotation,PanPivotOffset)*Mount));
		const FVector ToPoint=bDirectionOnly ? WorldTarget : (WorldTarget-Pose.GetLocation()).GetSafeNormal();
		return (Pose.GetRotation().GetForwardVector()-ToPoint).SizeSquared();
	};
	struct FSolution { double Pan, Tilt, Error; };
	FSolution Best{StartPan,StartTilt,ErrorAt(StartPan,StartTilt)};
	auto Travel=[&](const FSolution& S){return FMath::Abs(S.Pan-StartPan)+FMath::Abs(S.Tilt-StartTilt);};
	const int32 Across=FMath::Clamp(FMath::CeilToInt(FMath::Abs(PanRange)/20.),1,60);
	const int32 Down=FMath::Clamp(FMath::CeilToInt(FMath::Abs(TiltRange)/20.),1,36);
	// Refine the best pan at each tilt to consider the alternate yoke branch.
	for (int32 Y=0; Y<=Down; ++Y)
	{
		FSolution Candidate{StartPan,StartTilt,4.1};
		auto Try=[&](double P, double T)
		{
			P=FMath::Clamp(P,0.,1.);
			T=FMath::Clamp(T,0.,1.);
			const double E=ErrorAt(P,T);
			if (E<Candidate.Error) Candidate={P,T,E};
		};
		for (int32 X=0; X<=Across; ++X) Try(double(X)/Across,double(Y)/Down);
		for (double Step=1.; Step>1e-5; Step*=.5)
		{
			const FSolution Prior=Candidate;
			for (int32 DX=-1; DX<=1; ++DX) for (int32 DY=-1; DY<=1; ++DY)
				if (DX || DY) Try(Prior.Pan+Step*DX/Across,Prior.Tilt+Step*DY/Down);
		}
		if (Candidate.Error<Best.Error-1.e-9 || (Candidate.Error<1.e-9 && Travel(Candidate)<Travel(Best))) Best=Candidate;
	}
	OutError=FMath::RadiansToDegrees(2.*FMath::Asin(FMath::Clamp(FMath::Sqrt(Best.Error)*.5,0.,1.)));
	OutPan=static_cast<float>(Best.Pan);
	OutTilt=static_cast<float>(Best.Tilt);
	return FMath::IsFinite(OutError) && OutError<.1;
}
