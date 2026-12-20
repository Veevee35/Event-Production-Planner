// Copyright TSAV. All Rights Reserved.
#include "Audio/TSAVAudio.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "JsonObjectConverter.h"
#include "Serialization/JsonSerializer.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVAudio)

namespace TSAVAudio
{
	using K = ETSAVAudioKind;
	constexpr double MotorCenterZ=18.;
	constexpr double MotorEyeZ=FTSAVAudioCatalog::HoistRiseCm-1.;
	// Holes are front to rear, with the middle hole directly over box one.
	static double PickX(double HalfDepth,int32 Hole)
	{
		return .66*HalfDepth*(2.*(Hole-1)/(FTSAVAudioCatalog::PickHoles-1)-1.);
	}

	// Local setup is front = -X, across = Y, up = Z. X-series wedges are
	// shown lying on their side. Catalog dimensions retain the upright values.
	static FVector Cabinet(const FTSAVAudioModel& M)
	{
		if (M.Kind == K::Monitor && (M.Id==TEXT("la-x15hiq") || M.Id==TEXT("la-x12")))
			return FVector(M.WidthCm, M.HeightCm, M.DepthCm);
		if (M.Id.StartsWith(TEXT("meyer-um")) && M.Kind==K::Monitor)
			return FVector(M.HeightCm,M.WidthCm,M.DepthCm);
		return FVector(M.DepthCm, M.WidthCm, M.HeightCm);
	}

	// Inter-box rotation about the front lip keeps a continuous line of
	// grilles. If a fixed-depth module lacks rear taper, move the hinge aft
	// so the boxes cannot overlap as the lower hang curls toward the stage.
	struct FLayout
	{
		TArray<FTransform> Cabinets;
		FVector Size;
		double Taper = 0;
		FVector Top;
		FLayout(const FTSAVAudioModel& M, int32 Count, float Splay, bool bFlown, float Tilt,
			const TArray<float>& Angles, bool bSideways=false)
		{
			const FVector Half = Cabinet(M) * .5;
			double Largest = Angles.IsEmpty() ? Splay : 0.;
			for (float Gap : Angles) Largest = FMath::Max(Largest, static_cast<double>(Gap));
			if (M.Kind == K::Array)
			{
				const double MaxSlope = FMath::Tan(FMath::DegreesToRadians(.5 * Largest));
				Taper = FMath::Min(Half.Z * .66, FMath::Max(.07 * Half.Z, 2 * Half.X * MaxSlope));
			}
			double Pitch = Tilt;
			FBox Box(ForceInit);
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const double Relative = Index == 0 ? 0. : Angles.IsEmpty() ? Splay : Angles[Index-1];
				Pitch += Relative;
				const FQuat Q = FRotator(Pitch, 0, bSideways ? 90 : 0).Quaternion();
				FVector Center = FVector::ZeroVector;
				if (Index)
				{
					double HingeX = Half.X;
					if (M.Kind == K::Array)
					{
						const double Slope = FMath::Tan(FMath::DegreesToRadians(.5 * Relative));
						HingeX = Slope > .0001 ? FMath::Max(-Half.X, Half.X - Taper / Slope) : -Half.X;
					}
					const FVector Joint = Cabinets.Last().TransformPosition(FVector(HingeX, 0, -Half.Z));
					Center = Joint - Q.RotateVector(FVector(HingeX, 0, Half.Z));
				}
				Cabinets.Emplace(Q, Center);
				for (int32 Side : {-1, 1})
				for (int32 Edge : {-1, 1})
				{
					const double Z = Half.Z - (Side > 0 ? Taper : 0.);
					Box += Center + Q.RotateVector(FVector(Half.X * Side, Half.Y, Edge * Z));
					Box += Center + Q.RotateVector(FVector(Half.X * Side, -Half.Y, Edge * Z));
				}
			}
			Top = FVector(Cabinets[0].GetLocation().X, 0, Box.Max.Z);
			if (bFlown)
			{
				Box += Top + FVector(.84 * Half.X, Half.Y, 10);
				Box += Top + FVector(-.84 * Half.X, -Half.Y, 10);
			}
			Size = Box.GetSize();
			FVector Anchor = Box.GetCenter();
			// Keep the suspension frame over the pick as downstream angles change.
			if (bFlown) Anchor.X = Top.X;
			Anchor.Z = bFlown ? Box.Max.Z : Box.Min.Z;
			Top -= Anchor;
			for (auto& Pose : Cabinets) Pose.AddToTranslation(-Anchor);
		}
	};

	enum EFinish : int32 { Shell, Inset, Mesh, Rim, Alloy, Badge, Signal, FinishCount };

	// Batching by finish keeps the same number of draw calls for a single
	// cabinet and a complete curved hang. Only solid bodies block picking.
	struct FBatch
	{
		TArray<FVector> V, N;
		TArray<int32> T;
		void Face(const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& Out)
		{
			const int32 I = V.Num();
			FVector Normal = FVector::CrossProduct(B-A,C-A).GetSafeNormal();
			if (Normal.IsNearlyZero()) return;
			if ((Normal | Out) > 0)
				T.Append({I,I+2,I+1, I,I+3,I+2});
			else
			{
				T.Append({I,I+1,I+2, I,I+2,I+3});
				Normal = -Normal;
			}
			V.Append({A,B,C,D});
			for (int32 J=0; J<4; ++J) N.Add(Normal);
		}
	};

	struct FBuilder
	{
		FBatch B[FinishCount];
		FTransform Pose = FTransform::Identity;

		// Doubled-precision model coordinates throughout, including the
		// contact points between adjacent array elements.
		void Quad(EFinish Finish, FVector A, FVector P, FVector C, FVector D, FVector Normal)
		{
			B[Finish].Face(Pose.TransformPosition(A), Pose.TransformPosition(P), Pose.TransformPosition(C),
				Pose.TransformPosition(D), Pose.TransformVectorNoScale(Normal));
		}

		void Tile(EFinish Finish, FVector Center, FVector U, FVector V, FVector Normal)
		{
			Quad(Finish, Center-U-V, Center+U-V, Center+U+V, Center-U+V, Normal);
		}

		void Brick(EFinish Finish, FVector Center, FVector Dims)
		{
			const FVector X(.5*Dims.X,0,0), Y(0,.5*Dims.Y,0), Z(0,0,.5*Dims.Z);
			for (int32 S : {-1, 1})
			{
				Tile(Finish, Center+S*X, Y, Z, S*X);
				Tile(Finish, Center+S*Y, X, Z, S*Y);
				Tile(Finish, Center+S*Z, X, Y, S*Z);
			}
		}

		// Axial ring, including the annulus of the driver suspension.
		void Ring(EFinish Finish, FVector Center, FVector U, FVector V, double Radius, double Inner, int32 Segments=24)
		{
			const FVector Front = FVector::CrossProduct(V,U);
			FBatch& Batch = B[Finish];
			const FVector N = Pose.TransformVectorNoScale(Front).GetSafeNormal();
			const FVector P = Pose.TransformPosition(Center);
			int32 I = Batch.V.Num();
			for (int32 J=0; J<=Segments; ++J)
			{
				const double Angle = UE_TWO_PI * J / Segments;
				const FVector Vec = Pose.TransformVectorNoScale(U*FMath::Cos(Angle) + V*FMath::Sin(Angle));
				Batch.V.Add(P+Vec*Radius);
				Batch.V.Add(P+Vec*Inner);
				Batch.N.Add(N);
				Batch.N.Add(N);
				if (J < Segments)
				{
					Batch.T.Append({I,I+2,I+1});
					if (Inner > 0) Batch.T.Append({I+1,I+2,I+3});
					I += 2;
				}
			}
		}

		// An eight-corner enclosure with a tapered rear cross-section.
		void Body(double Front, double Back, double Width, double Bottom, double Upper,
			double RearLow, double RearHigh, double RearScale, double LipX)
		{
			const FVector A(Front,-Width,Bottom), B0(Front,Width,Bottom);
			const FVector C(LipX,Width,Upper), D(LipX,-Width,Upper);
			const FVector E(Back,-Width*RearScale,RearLow), F(Back,Width*RearScale,RearLow);
			const FVector G(Back,Width*RearScale,RearHigh), H(Back,-Width*RearScale,RearHigh);
			Quad(Shell,A,B0,C,D,-FVector::ForwardVector);
			Quad(Shell,E,F,G,H,FVector::ForwardVector);
			Quad(Shell,A,D,H,E,-FVector::RightVector);
			Quad(Shell,B0,C,G,F,FVector::RightVector);
			Quad(Shell,A,B0,F,E,-FVector::UpVector);
			Quad(Shell,D,C,G,H,FVector::UpVector);
		}

		void Electronics(const FTSAVAudioModel& M, FVector Half)
		{
			const double X=Half.X, Y=Half.Y, Z=Half.Z;
			const bool bRack = M.Id.StartsWith(TEXT("la-larak"));
			const bool bAmp = M.Kind==K::Amp;
			const double Dolly = bRack ? 14.9 : 0;
			const double R = Z-Dolly*.5, Mid = Dolly*.5;
			Brick(Shell, FVector(.2,0,Mid), FVector(X*2-.45,Y*2-.15,R*2-.1));
			if (bRack)
			{
				Brick(Shell, FVector(0,0,-Z+Dolly-1.6), FVector(X*1.97,Y*1.93,3.2));
				for (int32 Sy : {-1,1})
				for (int32 Sx : {-1,1})
				{
					const FVector Location(Sx*.65*X,Sy*.76*Y,-Z+4.6);
					Brick(Rim, Location+FVector(0,0,4),FVector(6.7,5.5,5.8));
					for (int32 F : {-1,1})
					{
						const FVector P=Location+FVector(0,F*2.,0);
						const FVector Right=F*FVector::ForwardVector;
						Ring(Inset,P,Right,FVector::UpVector,4.6,2.7,14);
						Ring(Alloy,P,Right,FVector::UpVector,2.7,0,14);
					}
				}
			}
			for (int32 S : {-1,1})
			{
				Brick(Rim,FVector(-X+.18,S*Y*.955,Mid),FVector(.36,Y*.09,1.96*R));
				for (int32 J : {-1,1})
					Ring(Inset, FVector(-X,S*Y*.957,Mid+J*.77*R), FVector::RightVector, FVector::UpVector,
						FMath::Min(.33,Y*.025), 0, 8);
			}
			const int32 Banks = bRack ? 4 : 1;
			const double H = R/Banks, W = Y*(bRack ? .82 : .90);
			for (int32 I=0; I<Banks; ++I)
			{
				const double Z0=Mid+R-H*(2*I+1);
				auto Front = [&](EFinish Finish, double Lateral, double Up, double Width, double Height, double Offset)
				{
					Tile(Finish,FVector(-X+Offset,W*Lateral,Z0+H*Up),FVector(0,Width*W,0),FVector(0,0,Height*H),-FVector::ForwardVector);
				};
				Front(Mesh,0,0,1,.955,.36);
				Front(Inset,-.18,.04,.235,.65,.29);
				Front(Signal,-.18,.04,.202,.45,.21);
				Front(Inset,-.18,.08,.159,.34,.14);
				for (int32 J=0; J<9; ++J)
					Front(Rim,-.92+.05*J,0,.014,.65,.23);
				for (int32 J=0; J<4; ++J)
				{
					Front(Signal,.15+.088*J,.29,.018,.065,.18);
					Front(Alloy,.15+.088*J,-.24,.024,.13,.18);
				}
				const double Radius = FMath::Min(W*.115,H*.56);
				Ring(Rim,FVector(-X+.24,.64*W,Z0),FVector::RightVector,FVector::UpVector,Radius,0);
				Ring(Alloy,FVector(-X+.12,.64*W,Z0),FVector::RightVector,FVector::UpVector,Radius*.89,Radius*.78);
				Front(Badge,.88,0,.052,.29,.12);
				const int32 Ports = FMath::Clamp(bAmp? M.Channels/(bRack ? 3 : 1) : 8, 2, 16);
				for (int32 J=0; J<Ports; ++J)
				{
					const double Y0 = W*((2.*J+1)/Ports-1);
					Ring(Inset,FVector(X,Y0,Z0),-FVector::RightVector,FVector::UpVector,
						FMath::Min(H*.45,W/Ports*.72),0,10);
				}
			}
		}

		// Low-poly hardware cylinders and cable sheaths. The coaxial rings
		// at electrical connectors are visual location guides only.
		void Tube(EFinish Finish, FVector Start, FVector End, double Radius, int32 N=8)
		{
			const FVector Axis=(End-Start).GetSafeNormal();
			if (Axis.IsNearlyZero()) return;
			FVector U,V;
			Axis.FindBestAxisVectors(U,V);
			FVector Prev=U*Radius;
			for (int32 I=1; I<=N; ++I)
			{
				const double A=UE_TWO_PI*I/N;
				const FVector Next=(U*FMath::Cos(A)+V*FMath::Sin(A))*Radius;
				Quad(Finish,Start+Prev,Start+Next,End+Next,End+Prev,Next+Prev);
				Prev=Next;
			}
		}

		void Speaker(const FTSAVAudioModel& M, const FVector& Half, double Taper, bool bFeet)
		{
			const bool bArray=M.Kind==K::Array, bSub=M.Kind==K::Sub, bMonitor=M.Kind==K::Monitor;
			const bool bMeyer=M.Id.StartsWith(TEXT("meyer-"));
			const bool bColumn=M.Id==TEXT("la-syva") || M.Id==TEXT("la-soka");
			const bool bUltra=M.Id.StartsWith(TEXT("meyer-ultrax"));
			const bool bLSeries=bArray && M.Id.StartsWith(TEXT("la-l"));
			const bool bInstall=M.Id.StartsWith(TEXT("meyer-ashby"));
			const double X=Half.X, Y=Half.Y, Z=Half.Z;
			const double Edge=FMath::Clamp(FMath::Min3(X,Y,Z)*.035,.10,.7);
			const double Width=Y-(bArray ? Edge*2.25 : Edge*.32);
			const double GrilleZ=bMonitor ? -.49*Z : -Z+Edge;
			const double LipX=bMonitor ? .28*X : -X+Edge;
			const double Slope=bArray || bSub || bMonitor || bColumn || bInstall ? 1. : .79;
			const double RearLow=bMonitor ? -Z+.82*Edge : -Z+Taper+Edge;
			const double RearHigh=bMonitor ? .025*Z : Z-Taper-Edge;
			if (bInstall)
			{
				Tube(Shell,FVector(-X+Edge,0,0),FVector(X,0,0),Y*.92,36);
				Ring(Mesh,FVector(-X+.7*Edge,0,0),FVector::RightVector,FVector::UpVector,.97*Y,0,36);
				Ring(Alloy,FVector(-X+.42*Edge,0,0),FVector::RightVector,FVector::UpVector,Y,.94*Y,36);
				Ring(Rim,FVector(X,0,0),-FVector::RightVector,FVector::UpVector,Y*.92,0,36);
				return;
			}
			Body(-X+Edge,X-Edge,Width,GrilleZ,Z-Edge,RearLow,RearHigh,Slope,LipX);
			if (bMonitor)
			{
				// Landing plate and rubber skid on the horizontal floor.
				Brick(Shell,FVector(.1*X,0,-.72*Z),FVector(1.67*X,1.94*Width,.49*Z));
			}
			const FVector Lower(-X+Edge,0,GrilleZ), Upper(LipX,0,Z-Edge);
			const FVector Up=(Upper-Lower).GetSafeNormal();
			const FVector Right=FVector::RightVector;
			const FVector Normal=FVector::CrossProduct(Up,Right);
			const FVector Origin=(Lower+Upper)*.5;
			const double FaceW=Width*.975, FaceH=(Upper-Lower).Size()*.49;
			const auto Face = [&](EFinish Finish,double Side,double Height,double W,double H,double Off)
			{
				Tile(Finish,Origin + Right*Side + Up*Height + Normal*(Edge*Off),Right*W,Up*H,Normal);
			};
			const auto Cone = [&](double Side, double Height, double Radius)
			{
				const FVector At=Origin+Right*Side+Up*Height;
				Ring(Inset,At+Normal*(Edge*.24),Right,Up,Radius,0);
				Ring(Mesh,At+Normal*(Edge*.31),Right,Up,Radius*.83,Radius*.35);
				Ring(Rim,At+Normal*(Edge*.38),Right,Up,Radius*.94,Radius*.90);
				Ring(Shell,At+Normal*(Edge*.45),Right,Up,Radius*.29,0,16);
			};
			Face(Mesh,0,0,FaceW,FaceH,.12);
			// Continuous framed grille with a recessed acoustic baffle.
			if (bLSeries)
			{
				const int32 Cells = M.Id.StartsWith(TEXT("la-l1")) ? 3 : 4;
				for (int32 J=0; J<Cells; ++J)
				{
					const double H=(2.*J+1-Cells)*FaceH/Cells;
					for (int32 S : {-1,1}) Cone(S*.52*FaceW,H,FMath::Min(FaceH*.87/Cells,FaceW*.345));
					Face(Inset,0,H,FaceW*.125,FaceH*.94/Cells,.51);
					if (J>0) Face(Rim,0,H-FaceH/Cells,FaceW*.985,Edge*.37,.79);
				}
			}
			else if (bArray || M.Id.StartsWith(TEXT("meyer-mjf")))
			{
				const bool bSingle=M.Id.StartsWith(TEXT("la-a"));
				const double R=FMath::Min(FaceW*(bSingle ? .53 : .377),FaceH*.92);
				Cone(-FaceW*(bSingle ? .38 : .532),0,R);
				if (!bSingle) Cone(FaceW*.532,0,R);
				const double Offset=bSingle ? FaceW*.53 : 0;
				Face(Inset,Offset,0,FaceW*(bSingle ? .37 : .121),FaceH*.89,.44);
				for (int32 S : {-1,1})
					Face(Rim,Offset+S*FaceW*(bSingle ? .25 : .087),0,FaceW*.013,FaceH*.806,.48);
			}
			else if (bSub)
			{
				const bool bDouble=M.Id==TEXT("la-ks28") || M.Id==TEXT("la-k1sb") || M.Id==TEXT("la-sb28")
					|| M.Id==TEXT("la-cs1") || M.Id.StartsWith(TEXT("meyer-1100")) || M.Id==TEXT("meyer-vlfc")
					|| M.Id.EndsWith(TEXT("hp")) || M.Id==TEXT("la-sb218") || M.Id==TEXT("meyer-m1dsub")
					|| M.Id==TEXT("meyer-m2dsub") || M.Id==TEXT("meyer-m3dsub") || M.Id==TEXT("meyer-usw1p")
					|| M.Id==TEXT("meyer-ums1p");
				if (bDouble)
				{
					for (int32 S : {-1,1}) Cone(S*FaceW*.51,0,FMath::Min(FaceH*.91,FaceW*.415));
					Face(Inset,0,0,FaceW*.058,FaceH*.92,.5);
				}
				else if (M.Id==TEXT("la-syvalow") || M.Id==TEXT("meyer-usw210p") ||
					M.Id.StartsWith(TEXT("la-sb6")) || M.Id.StartsWith(TEXT("meyer-650")))
				{
					for (int32 S : {-1,1}) Cone(0,S*FaceH*.48,FMath::Min(FaceH*.425,FaceW*.87));
				}
				else
				{
					const double R = FMath::Min(FaceH,FaceW)*.91;
					Cone(0,0,R);
					for (int32 S : {-1,1})
						Face(Inset,S*FaceW*.92,0,FaceW*.045,FaceH*.73,.5);
				}
			}
			else if (bColumn || bUltra || M.Id.StartsWith(TEXT("meyer-upm")))
			{
				const int32 Cells=bColumn ? 7 : 2;
				for (int32 I=0; I<Cells; ++I)
				{
					const double H=Cells==2 ? (I ? .6 : -.6)*FaceH : (2.*I+1-Cells)*FaceH/Cells;
					Cone(0,H,FMath::Min(FaceW*.86,FaceH*(Cells==2 ? .354 : .115)));
				}
				if (!bColumn) Face(Inset,0,0,FaceW*.78,FaceH*.183,.53);
			}
			else
			{
				const bool bCoax=!bMeyer || FaceH<1.35*FaceW;
				Cone(0,bCoax ? 0 : -FaceH*.32,FMath::Min(FaceW*.896,(bCoax ? .874 : .62)*FaceH));
				if (!bCoax) Face(Inset,0,FaceH*.61,FaceW*.8,FaceH*.31,.51);
			}
			// Lightly louvered faces show the transducer layout at close
			// range without thousands of individual grille perforations.
			const int32 Ribs=FMath::Clamp(FMath::RoundToInt(2*FaceH/1.15),9,65);
			for (int32 J=0; J<Ribs; ++J)
			{
				const double H=(2.*J+1-Ribs)*FaceH/Ribs;
				Face(Shell,0,H,FaceW*.993,.52*FaceH/Ribs,.67);
			}
			for (int32 S : {-1,1})
			{
				Face(Rim,0,S*FaceH*.986,FaceW,.016*FaceH,.83);
				Face(Rim,S*FaceW*.982,0,.018*FaceW,FaceH,.84);
			}
			const double BSize=FMath::Min3(1.9,FaceW*.103,FaceH*.096);
			const double By=bArray?0:FaceW*.708;
			const double Bz=-FaceH*.813;
			Face(Inset,By,Bz,BSize*1.22,BSize,.91);
			if (bMeyer)
			{
				Face(Badge,By,Bz,BSize*.985,BSize*.38,.955);
				Face(Alloy,By,Bz,BSize*.76,BSize*.1,1);
			}
			else
			{
				Face(Badge,By,Bz,BSize*.758,BSize*.749,.954);
				Face(Inset,By+.12*BSize,Bz+.11*BSize,.435*BSize,.452*BSize,1);
			}

			const double RearCenter=.5*(RearLow+RearHigh);
			const double RearRadius=.5*(RearHigh-RearLow);
			for (int32 S : {-1,1})
			{
				// Recessed handle cups and short crossbars. Keep them on
				// the side skin even when the rear passes through a taper.
				const double HandleX=bMonitor ? .496*X : .01*X;
				const double HandleZ=bMonitor ? -.16*Z : 0;
				const double Offset=(HandleX+X-Edge)/(2*(X-Edge));
				const FVector U(X-Edge, S*.5*Width*(Slope-1.),0);
				const FVector L=U.GetSafeNormal();
				const FVector Side=FVector::CrossProduct(FVector::UpVector,L)*S;
				const FVector C(HandleX,S*Width*FMath::Lerp(1.,Slope,Offset),HandleZ);
				const double Span=FMath::Min(X*(bMonitor?.21:.357),11.);
				const double Height=FMath::Min(Z*(bMonitor?.14:.283),5.8);
				Tile(Rim,C+Side*(Edge*.056),L*Span,FVector(0,0,Height),Side);
				Tile(Inset,C+Side*(Edge*.118),L*(.84*Span),FVector(0,0,.835*Height),Side);
				Tile(Mesh,C+Side*(Edge*.182),L*(.82*Span),FVector(0,0,.17*Height),Side);
				if (bArray)
				{
					for (int32 J : {-1,1})
					{
						const double RailX=X*(J<0 ? -.855 : .76);
						const double RailZ=Z-Taper*(J<0 ? .10 : .91)-Edge;
						const double RailY=S*(Width+.94*Edge);
						Brick(Rim,FVector(RailX,RailY,0),FVector(.103*X,1.8*Edge,2*RailZ));
						for (int32 H : {-1,1})
						{
							const FVector Pin(RailX,S*(Y-.06*Edge),H*.84*RailZ);
							const double PinRadius=FMath::Min3(.77,.046*X,.11*RailZ);
							Ring(Alloy,Pin,S*FVector::ForwardVector,FVector::UpVector,PinRadius,PinRadius*.4,10);
						}
					}
				}
				if (bFeet)
				{
					for (int32 J : {-1,1})
					{
						const double Z0=-Z;
						const double E=bMonitor ? .12*Z : Edge + (J<0?.20:.90)*Taper;
						Brick(Inset,FVector(J*.655*X,S*.63*Width,Z0+E*.72),FVector(.25*X,.217*Width,E*1.44));
					}
				}
			}
			// Heat sink, sockets and status point on the rear service panel.
			const double PlateW=FMath::Min(Width*Slope*.655,16.);
			const double PlateH=RearRadius*.785;
			const FVector Plate(X-Edge*.8,0,RearCenter);
			Tile(Inset,Plate,FVector(0,PlateW,0),FVector(0,0,PlateH),FVector::ForwardVector);
			const int32 Jacks=M.bPowered?3:2;
			for (int32 J=0; J<Jacks; ++J)
			{
				const FVector P=Plate+FVector(Edge*.29,PlateW*((2.*J+1)/Jacks-1.),-PlateH*.48);
				const double R=FMath::Min3(PlateW*.72/Jacks,PlateH*.34,1.39);
				Ring(J==0 && M.bPowered ? Badge : Alloy,P,-Right,FVector::UpVector,R,.63*R,12);
			}
			for (int32 J=0; J<9; ++J)
				Tile(Rim,Plate+FVector(.46*Edge,(J-4)*.19*PlateW,.42*PlateH),
					FVector(0,.054*PlateW,0),FVector(0,0,.39*PlateH),FVector::ForwardVector);
			if (M.bPowered)
				Ring(Signal,Plate+FVector(.51*Edge,.91*PlateW,.82*PlateH),-Right,FVector::UpVector,
					FMath::Min(.196,PlateH*.064),0,8);
		}

		// One barrel and chain bag per pick. The upper eye is also the origin
		// of the dynamic chain that reaches the selected ceiling surface.
		void Hoist(const FVector& Foot, double Radius, double Span)
		{
			auto At=[Foot](double X,double Y,double Z){return Foot+FVector(X,Y,Z);};
			const FVector U=FVector::ForwardVector, V=FVector::UpVector;
			Tube(Alloy,At(0,0,-2),At(0,0,10),1.1);
			Brick(Shell,At(0,0,18),FVector(2*Radius,Span*.84,20));
			Brick(Rim,At(0,0,18),FVector(2*Radius+.5,Span*.34,21));
			Tube(Inset,At(0,-Span*.95,18),At(0,Span*.55,18),Radius,18);
			for (int32 S : {-1,1})
			{
				const FVector Hub=At(0,S<0 ? -Span*.95 : Span*.55,18);
				Ring(Rim,Hub,U*S,V,Radius,0,18);
				Ring(Badge,Hub+FVector(0,S*.09,0),U*S,V,.82*Radius,.67*Radius,18);
				Ring(Inset,Hub+FVector(0,S*.12,0),U*S,V,.45*Radius,0,18);
			}
			Brick(Inset,At(0,Span*.73,14),FVector(1.42*Radius,Span*.5,19));
			Brick(Rim,At(0,Span*.73,23),FVector(1.5*Radius,Span*.53,2));
			Tube(Alloy,At(0,0,28),At(0,0,31),1.4);
			for (int32 S : {-1,1})
				Ring(Alloy,At(0,.54*S,FTSAVAudioCatalog::HoistRiseCm-3),U*S,V,3,1.42,16);
		}

		// Preview hardware. The rail system, short cable links and pickup eyes
		// are visual guides and must not be used as rigging specifications.
		void Hardware(const FLayout& Layout, FVector Half, bool bFlown, bool bArray,
			int32 Motors, int32 PickPoint, TArray<FVector>& Eyes)
		{
			Pose=FTransform::Identity;
			const double X=Half.X, Y=Half.Y, Z=Half.Z;
			const double Rail=FMath::Min3(2.4,.165*X,.19*Y);
			const FVector Top=Layout.Top;
			if (bFlown)
			{
				for (int32 S : {-1,1})
				{
					Brick(Shell,Top+FVector(0,S*(Y-.5*Rail),3.25),FVector(1.68*X,Rail,5.75));
					Brick(Rim,Top+FVector(.74*S*X,0,3.25),FVector(Rail,2*Y,5.4));
					for (int32 Hole=1; Hole<=FTSAVAudioCatalog::PickHoles; ++Hole)
						Ring(Inset,Top+FVector(PickX(X,Hole),S*Y,3.27),S*FVector::ForwardVector,
							FVector::UpVector,FMath::Min(.046*X,.69),0,10);
				}
				// In direct tilt mode use the closest preview hole over the box centers.
				double Center=0;
				for (const auto& Box:Layout.Cabinets) Center+=Box.GetLocation().X;
				Center/=Layout.Cabinets.Num();
				if (!PickPoint)
					PickPoint=FMath::Clamp(FMath::RoundToInt((Center/(.66*X)+1.)*.5*(FTSAVAudioCatalog::PickHoles-1))+1,
						1,FTSAVAudioCatalog::PickHoles);
				for (int32 I=0; I<Motors; ++I)
				{
					const double Offset=PickX(X,Motors==1 ? PickPoint : (I==0 ? 2 : FTSAVAudioCatalog::PickHoles-1));
					Brick(Rim,Top+FVector(Offset,0,3.25),FVector(Rail*.79,2*Y-Rail,5.4));
					Brick(Alloy,Top+FVector(Offset,0,6.4),FVector(1.12*Rail,2*Rail,.92));
					for (int32 Face : {-1,1})
						Ring(Alloy,Top+FVector(Offset,.34*Face,8.23),Face*FVector::ForwardVector,
							FVector::UpVector,1.76,.85,16);
					Hoist(FVector(Offset,0,0),FMath::Min(10.,.33*X),FMath::Min(22.,.98*Y));
					Eyes.Emplace(Offset,0,MotorEyeZ);
				}
			}
			if (!bFlown && !bArray && Layout.Cabinets.Num()<2) return;
			for (int32 I=0; I<Layout.Cabinets.Num(); ++I)
			{
				if (!bFlown && I==0) continue;
				const auto& Current=Layout.Cabinets[I];
				if (bArray || bFlown)
				{
					for (int32 Side : {-1,1})
					for (int32 Edge : {-1,1})
					{
						const double Y0=Side*(Y-Rail*.41);
						const double X0=(Edge<0 ? -.855 : .76)*X;
						const double Z0=(Z-(Edge<0 ? .10 : .91)*Layout.Taper)*.84;
						const FVector A=Current.TransformPosition(FVector(X0,Y0,Z0));
						const FVector C=I==0 ? Top+FVector(Edge*.74*X,Y0,2.6) :
							Layout.Cabinets[I-1].TransformPosition(FVector(X0,Y0,-Z0));
						Tube(Rim,A,C,Rail*.35);
					}
				}
				const FVector Socket=Current.TransformPosition(FVector(X,.12*Y,-.26*Z));
				const FVector Above=I==0 ? Top+FVector(X*.735,.22*Y,4.55) :
					Layout.Cabinets[I-1].TransformPosition(FVector(X,-.12*Y,-.26*Z));
				const FVector Mid=(Socket+Above)*.5+FVector(0,.12*Y,0);
				Tube(Inset,Socket,Mid,.28,6);
				Tube(Inset,Mid,Above,.28,6);
			}
		}

		bool Submit(UProceduralMeshComponent* Component, bool bMeyer)
		{
			UMaterialInterface* Surface=LoadObject<UMaterialInterface>(nullptr,
				TEXT("/Game/TSAV/Materials/M_TSAVScenery.M_TSAVScenery"));
			if (!Surface || B[Shell].V.IsEmpty()) return false;
			const FColor Colors[FinishCount] = {
				bMeyer ? FColor(40,45,51) : FColor(47,44,42),
				FColor(10,12,14), FColor(34,36,39), FColor(69,75,80), FColor(145,151,154),
				bMeyer ? FColor(32,139,188) : FColor(216,166,86), FColor(72,223,184)
			};
			Component->ClearAllMeshSections();
			for (int32 I=0; I<FinishCount; ++I)
			{
				FBatch& Part=B[I];
				if (Part.V.IsEmpty()) continue;
				Component->CreateMeshSection_LinearColor(I,Part.V,Part.T,Part.N,TArray<FVector2D>(),
					TArray<FLinearColor>(),TArray<FProcMeshTangent>(),I==Shell);
				if (auto* MID=Component->CreateDynamicMaterialInstance(I,Surface))
				{
					MID->SetVectorParameterValue(TEXT("Color"),FLinearColor::FromSRGBColor(Colors[I]));
					// A small diffuse floor preserves dark grille detail in the
					// fixed-exposure stage view, including within self-shadow.
					constexpr float Ambient[FinishCount]={6.f,1.1f,4.4f,6.f,3.5f,7.5f,15.f};
					MID->SetScalarParameterValue(TEXT("Fill"),Ambient[I]);
					MID->SetScalarParameterValue(TEXT("Roughness"),I==Alloy?.3f:.72f);
				}
			}
			return true;
		}
	};
}

bool FTSAVAudioCatalog::Valid(int32 Count, float SplayDeg, float TiltDeg, const TArray<float>& JointAnglesDeg)
{
	if (Count<1 || Count>32 || !FMath::IsFinite(SplayDeg) || SplayDeg<0 || SplayDeg>15 ||
		!FMath::IsFinite(TiltDeg) || TiltDeg < -45 || TiltDeg>75) return false;
	if (JointAnglesDeg.IsEmpty()) return TiltDeg+(Count-1)*SplayDeg<=85.0001f;
	if (JointAnglesDeg.Num()!=Count-1) return false;
	double Aim=TiltDeg;
	for (float Angle : JointAnglesDeg)
	{
		if (!FMath::IsFinite(Angle) || Angle<0 || Angle>15) return false;
		Aim+=Angle;
	}
	return Aim<=85.0001;
}

FVector FTSAVAudioCatalog::SizeCm(const FTSAVAudioModel& Model, int32 Count, float SplayDeg, bool bFlown,
	float TiltDeg, const TArray<float>& JointAnglesDeg, bool bSideways)
{
	if (!Valid(Count,SplayDeg,TiltDeg,JointAnglesDeg)) return FVector::ZeroVector;
	return TSAVAudio::FLayout(Model,Count,SplayDeg,bFlown,TiltDeg,JointAnglesDeg,bSideways).Size;
}

float FTSAVAudioCatalog::PickTiltDeg(const FTSAVAudioModel& Model, int32 Count, float SplayDeg,
	const TArray<float>& JointAnglesDeg, int32 PickPoint)
{
	// Use the unpitched, splayed assembly to estimate the direction from the
	// chosen bracket hole to the common center of the identical cabinets.
	if (PickPoint<1 || PickPoint>PickHoles || !Valid(Count,SplayDeg,-45.f,JointAnglesDeg)) return 0.f;
	const TSAVAudio::FLayout Level(Model,Count,SplayDeg,true,0,JointAnglesDeg);
	FVector Center=FVector::ZeroVector;
	for (const auto& Box:Level.Cabinets) Center+=Box.GetLocation();
	Center/=Count;
	const double X=TSAVAudio::PickX(TSAVAudio::Cabinet(Model).X*.5,PickPoint);
	return FMath::RadiansToDegrees(FMath::Atan2(X-Center.X,-Center.Z));
}

ATSAVAudioActor::ATSAVAudioActor()
{
	PrimaryActorTick.bCanEverTick=false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	Geometry=CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Audio equipment"));
	Geometry->SetupAttachment(RootComponent);
	Geometry->SetMobility(EComponentMobility::Movable);
	Geometry->SetCollisionProfileName(TEXT("BlockAll"));
	Geometry->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Geometry->SetCanEverAffectNavigation(false);
	Geometry->bUseComplexAsSimpleCollision=true;
	CreateDefaultSubobject<UTSAVSceneObjectComponent>(TEXT("Scene identity"))->ObjectType=ETSAVObjectType::Scenic;
}

bool ATSAVAudioActor::Configure(const FString& Id, int32 Count, float SplayDeg, bool bFlown, float TiltDeg,
	const TArray<float>& JointAnglesDeg, int32 Motors, int32 PickPoint, bool bSideways)
{
	using namespace TSAVAudio;
	const FTSAVAudioModel* Model=FTSAVAudioCatalog::Find(Id);
	if (!Model || Motors<1 || Motors>2 || PickPoint<0 || PickPoint>FTSAVAudioCatalog::PickHoles ||
		(PickPoint && (!bFlown || Motors!=1)) ||
		(bSideways && (bFlown || Count!=1 || Model->Kind!=K::Fill || TiltDeg!=0))) return false;
	if (PickPoint) TiltDeg=FTSAVAudioCatalog::PickTiltDeg(*Model,Count,SplayDeg,JointAnglesDeg,PickPoint);
	if (!FTSAVAudioCatalog::Valid(Count,SplayDeg,TiltDeg,JointAnglesDeg)) return false;
	const FLayout Layout(*Model,Count,SplayDeg,bFlown,TiltDeg,JointAnglesDeg,bSideways);
	const FVector Half=Cabinet(*Model)*.5;
	const bool bElectronics = Model->Kind==K::Amp || Model->Kind==K::Processor;
	FBuilder Build;
	for (int32 I=0; I<Count; ++I)
	{
		Build.Pose=Layout.Cabinets[I];
		if (bElectronics) Build.Electronics(*Model,Half);
		else Build.Speaker(*Model,Half,Layout.Taper,!bSideways && !bFlown && (I==Count-1 || Model->Kind!=K::Array));
	}
	TArray<FVector> Eyes;
	if (!bElectronics || bFlown) Build.Hardware(Layout,Half,bFlown,Model->Kind==K::Array,Motors,PickPoint,Eyes);
	if (bSideways)
	{
		// A rolled, tapered fill has a narrower rear. Support both ends at deck
		// height using the actual flank rather than the upright cabinet height.
		Build.Pose=FTransform::Identity;
		const bool bStraight=Model->Id==TEXT("la-syva") || Model->Id==TEXT("la-soka") || Model->Id.StartsWith(TEXT("meyer-ashby"));
		for (int32 End:{-1,1})
		{
			const double Rise=FMath::Max(.6,Half.Y*(bStraight ? .1 : End<0 ? .07 : .20));
			Build.Brick(Inset,FVector(End*Half.X*.62,0,Rise*.5),FVector(.19*Half.X,Half.Z*.78,Rise));
		}
	}
	if (!Build.Submit(Geometry,Id.StartsWith(TEXT("meyer-")))) return false;
	AudioState.ModelId=Model->Id;
	AudioState.Count=Count;
	AudioState.SplayDeg=SplayDeg;
	AudioState.TiltDeg=TiltDeg;
	AudioState.bFlown=bFlown;
	AudioState.Motors=bFlown ? Motors : 1;
	AudioState.PickPoint=PickPoint;
	AudioState.bSideways=bSideways;
	HoistEyes=MoveTemp(Eyes);
	if (JointAnglesDeg.IsEmpty()) AudioState.JointAnglesDeg.Init(SplayDeg,Count-1);
	else AudioState.JointAnglesDeg=JointAnglesDeg;
	return true;
}

void ATSAVAudioActor::GetMotorPositions(TArray<FVector>& Out) const
{
	Out.Reset();
	for (const FVector& Eye:HoistEyes)
		Out.Add(GetActorTransform().TransformPosition(FVector(Eye.X,Eye.Y,TSAVAudio::MotorCenterZ)));
}

void ATSAVAudioActor::AppendCeilingPicks(TArray<FVector>& Out) const
{
	for (const FVector& Eye:HoistEyes) Out.Add(GetActorTransform().TransformPosition(Eye));
}

FString ATSAVAudioActor::CaptureTSAVState() const
{
	FString Json;
	FJsonObjectConverter::UStructToJsonObjectString(AudioState,Json);
	return Json;
}

bool ATSAVAudioActor::RestoreTSAVState(const FString& State)
{
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(State),Root) || !Root) return false;
	double Version;
	if (!Root->TryGetNumberField(TEXT("version"),Version) || (Version!=1 && Version!=2 && Version!=3)) return false;
	if (Version<3)
	{
		// Preserve the two suspension points in existing shows.
		Root->SetNumberField(TEXT("motors"),2);
		Root->SetNumberField(TEXT("pickPoint"),0);
		Root->SetBoolField(TEXT("bSideways"),false);
	}
	if (Version==1)
	{
		// A v1 show had a single splay. Supply the missing field before strict validation.
		if (Root->HasField(TEXT("jointAnglesDeg"))) return false;
		Root->SetArrayField(TEXT("jointAnglesDeg"),TArray<TSharedPtr<FJsonValue>>());
	}
	const TArray<TSharedPtr<FJsonValue>>* Angles=nullptr;
	if (!Root->TryGetArrayField(TEXT("jointAnglesDeg"),Angles) || !Angles || Angles->Num()>31) return false;
	for (const auto& V:*Angles) if (!V.IsValid() || V->Type!=EJson::Number) return false;
	FTSAVAudioState Value;
	return FJsonObjectConverter::JsonObjectToUStruct(Root.ToSharedRef(),&Value,0,0,true) &&
		(Version==1 || Value.Count==Value.JointAnglesDeg.Num()+1) &&
		Configure(Value.ModelId,Value.Count,Value.SplayDeg,Value.bFlown,Value.TiltDeg,Value.JointAnglesDeg,
			Value.Motors,Value.PickPoint,Value.bSideways);
}

FVector ATSAVAudioActor::GetCabinetFaces(TArray<FTransform>& Out) const
{
	Out.Reset();
	const FTSAVAudioModel* Model=GetModel();
	if(!Model)return FVector::ZeroVector;
	FVector Size=TSAVAudio::Cabinet(*Model);
	if (IsSideways()) Swap(Size.Y,Size.Z);
	const TSAVAudio::FLayout Layout(*Model,GetCount(),GetSplayDeg(),IsFlown(),GetTiltDeg(),GetJointAnglesDeg(),IsSideways());
	for(const auto& Pose:Layout.Cabinets)
	{
		FTransform Face=Pose;
		Face.SetTranslation(Pose.TransformPosition(FVector(-Size.X*.5,0,0)));
		Out.Add(Face*GetActorTransform());
	}
	return Size;
}
