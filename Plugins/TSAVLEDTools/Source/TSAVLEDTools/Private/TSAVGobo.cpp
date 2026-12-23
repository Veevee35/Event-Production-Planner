// Copyright TSAV. All Rights Reserved.
#include "TSAVGobo.h"
#include "Engine/Texture2D.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"
#include "TextureResource.h"

THIRD_PARTY_INCLUDES_START
#include "pugixml.hpp"
#include "nanosvg.h"
#include "nanosvgrast.h"
THIRD_PARTY_INCLUDES_END

namespace TSAVGobo
{
	// The engine vector renderer takes a mutable string. Give it a new document
	// containing only passive geometry; never pass original XML or a file path.
	static bool ValidTransform(const FString& Input)
	{
		const TCHAR* P=*Input;
		auto Space=[&]() { while (*P && (FChar::IsWhitespace(*P) || *P==',')) ++P; };
		Space();
		int32 Count=0;
		while (*P)
		{
			const TCHAR* Start=P;
			while (FChar::IsAlpha(*P)) ++P;
			const FString Op(int32(P-Start),Start);
			Space();
			if (*P!='(' || ++Count>32) return false;
			++P;
			Space();
			int32 N=0;
			while (*P && *P!=')')
			{
				const TCHAR* Number=P;
				if (*P=='+' || *P=='-') ++P;
				const TCHAR* Digits=P;
				while (FChar::IsDigit(*P)) ++P;
				if (*P=='.') { ++P; while (FChar::IsDigit(*P)) ++P; }
				if (P==Digits || (P-Digits==1 && *Digits=='.')) return false;
				if (*P=='e' || *P=='E')
				{
					++P;
					if (*P=='+' || *P=='-') ++P;
					if (!FChar::IsDigit(*P)) return false;
					while (FChar::IsDigit(*P)) ++P;
				}
				if (P-Number>48 || ++N>6) return false;
				const double Value=FCString::Atod(*FString(int32(P-Number),Number));
				if (!FMath::IsFinite(Value) || FMath::Abs(Value)>1.e7) return false;
				Space();
			}
			if (*P!=')') return false;
			if (Op==TEXT("matrix")) { if (N!=6) return false; }
			else if (Op==TEXT("translate") || Op==TEXT("scale")) { if (N!=1 && N!=2) return false; }
			else if (Op==TEXT("rotate")) { if (N!=1 && N!=3) return false; }
			else if (Op==TEXT("skewX") || Op==TEXT("skewY")) { if (N!=1) return false; }
			else return false;
			++P;
			Space();
		}
		return true;
	}

	struct FGeometry
	{
		int32 Elements=0;
		FString XML;
		TMap<FString,FString> Styles;
		// Expand simple Illustrator .class selectors before passing shapes to NanoSVG.
		bool ReadStyles(FString Rules)
		{
			if (Rules.Len()>32768 || Rules.Contains(TEXT("@import")) || Rules.Contains(TEXT("url("))) return false;
			Rules.TrimStartAndEndInline();
			int32 Groups=0;
			while (!Rules.IsEmpty())
			{
				if (++Groups>128) return false;
				FString Names, Body, Rest;
				if (!Rules.Split(TEXT("{"),&Names,&Body) || !Body.Split(TEXT("}"),&Rules,&Rest)) return false;
				TArray<FString> Selectors;
				Names.ParseIntoArray(Selectors,TEXT(","));
				for (FString& Key:Selectors)
				{
					Key.TrimStartAndEndInline();
					if (!Key.RemoveFromStart(TEXT(".")) || Key.IsEmpty() || Key.Len()>128 || Rules.Len()>4096 || Styles.Num()>128) return false;
					Styles.Add(Key,Rules);
				}
				Rules=MoveTemp(Rest);
				Rules.TrimStartAndEndInline();
			}
			return true;
		}

		bool Attribute(const FString& Key, const FString& Value)
		{
			static const TSet<FString> Allowed={
				TEXT("d"),TEXT("points"),TEXT("x"),TEXT("y"),TEXT("cx"),TEXT("cy"),TEXT("r"),TEXT("rx"),TEXT("ry"),
				TEXT("x1"),TEXT("x2"),TEXT("y1"),TEXT("y2"),TEXT("width"),TEXT("height"),TEXT("viewBox"),
				TEXT("preserveAspectRatio"),TEXT("transform"),TEXT("fill"),TEXT("opacity"),TEXT("fill-opacity"),
				TEXT("fill-rule"),TEXT("display"),TEXT("stroke"),TEXT("stroke-opacity"),TEXT("stroke-width"),
				TEXT("stroke-linejoin"),TEXT("stroke-linecap"),TEXT("stroke-miterlimit")
			};
			if (Key.StartsWith(TEXT("on")) || Key.EndsWith(TEXT("href")) || Key==TEXT("src") ||
				Key==TEXT("filter") || Key==TEXT("clip-path") || Key==TEXT("mask") ||
				(Key==TEXT("stroke-dasharray") && Value!=TEXT("none")) || Value.Contains(TEXT("url("))) return false;
			if (!Allowed.Contains(Key)) return true;
			if (Value.Contains(TEXT("\"")) || Value.Contains(TEXT("<")) || Value.Contains(TEXT(">")) ||
				(Key==TEXT("transform") && !ValidTransform(Value))) return false;
			XML+=TEXT(" ")+Key+TEXT("=\"")+Value+TEXT("\"");
			return XML.Len()<=MaxBytes;
		}

		// Inkscape saves document properties, page guides and RDF metadata
		// next to its artwork. Never feed those elements into the rasterizer.
		bool Metadata(pugi::xml_node Node, int32 Depth)
		{
			if (++Elements>4096 || Depth>48) return false;
			if (Node.type()==pugi::node_pcdata || Node.type()==pugi::node_cdata) return true;
			const FString Tag=UTF8_TO_TCHAR(Node.name());
			if (Tag!=TEXT("metadata") && !Tag.StartsWith(TEXT("sodipodi:")) && !Tag.StartsWith(TEXT("inkscape:")) &&
				!Tag.StartsWith(TEXT("rdf:")) && !Tag.StartsWith(TEXT("cc:")) && !Tag.StartsWith(TEXT("dc:"))) return false;
			for (const auto A:Node.attributes())
			{
				const FString Key=UTF8_TO_TCHAR(A.name());
				if (Key.EndsWith(TEXT("href")) || Key.StartsWith(TEXT("on")) || Key==TEXT("src")) return false;
			}
			for (auto Child:Node.children()) if (!Metadata(Child,Depth+1)) return false;
			return true;
		}

		bool Append(pugi::xml_node Node, int32 Depth)
		{
			if (++Elements>4096 || Depth>48 || Node.type()!=pugi::node_element) return false;
			const FString Tag=UTF8_TO_TCHAR(Node.name());
			if (Depth==0 && Tag!=TEXT("svg")) return false;
			if (Tag==TEXT("metadata") || Tag==TEXT("sodipodi:namedview")) return Metadata(Node,Depth);
			if (Tag==TEXT("style") || Tag==TEXT("desc") || Tag==TEXT("title"))
			{
				for (auto Child:Node.children()) if (Child.type()==pugi::node_element) return false;
				for (const auto A:Node.attributes())
				{
					const FString Key=UTF8_TO_TCHAR(A.name());
					if (Key.StartsWith(TEXT("on")) || Key.EndsWith(TEXT("href")) || Key==TEXT("src")) return false;
				}
				return Tag!=TEXT("style") || ReadStyles(UTF8_TO_TCHAR(Node.child_value()));
			}
			static const TSet<FString> Shapes={TEXT("g"),TEXT("defs"),TEXT("path"),TEXT("rect"),TEXT("circle"),
				TEXT("ellipse"),TEXT("polygon"),TEXT("polyline"),TEXT("line")};
			if (Depth && !Shapes.Contains(Tag)) return false;
			XML+=TEXT("<")+Tag;
			int32 Attributes=0;
			for (const auto A:Node.attributes())
			{
				if (++Attributes>96) return false;
				const FString Key=UTF8_TO_TCHAR(A.name()), Value=UTF8_TO_TCHAR(A.value());
				if (Key==TEXT("class") || Key==TEXT("style"))
				{
					FString Style=Value;
					if (Key==TEXT("class"))
					{
						const FString* Match=Styles.Find(Value);
						if (!Match) continue;
						Style=*Match;
					}
					TArray<FString> Declarations;
					Style.ParseIntoArray(Declarations,TEXT(";"));
					for (FString& Decl:Declarations)
					{
						Decl.TrimStartAndEndInline();
						if (Decl.IsEmpty()) continue;
						FString Property,Setting;
						if (++Attributes>96 || !Decl.Split(TEXT(":"),&Property,&Setting) ||
							!Attribute(Property.TrimStartAndEnd(),Setting.TrimStartAndEnd())) return false;
					}
				}
				else if (!Attribute(Key,Value)) return false;
			}
			XML+=TEXT(">");
			for (auto Child:Node.children()) if (!Append(Child,Depth+1)) return false;
			XML+=TEXT("</")+Tag+TEXT(">");
			return XML.Len()<=MaxBytes;
		}
	};

	static bool Decode(const FString& SVG, TArray<uint8>& Gray, FString& Error)
	{
		if (SVG.IsEmpty() || SVG.Len()>MaxBytes)
		{
			Error=TEXT("Choose an SVG up to 1 MiB.");
			return false;
		}
		FTCHARToUTF8 Bytes(*SVG,SVG.Len());
		pugi::xml_document Doc;
		FGeometry Geometry;
		if (Bytes.Length()>MaxBytes || FCString::Strlen(*SVG)!=SVG.Len() || SVG.Contains(TEXT("<!DOCTYPE")) ||
			SVG.Contains(TEXT("<!ENTITY")) || SVG.Contains(TEXT("<?xml-stylesheet")) ||
			!Doc.load_buffer(Bytes.Get(),Bytes.Length(),pugi::parse_default,pugi::encoding_utf8) ||
			!Doc.document_element() || Doc.document_element().next_sibling() ||
			!Geometry.Append(Doc.document_element(),0))
		{
			Error=TEXT("Use a static SVG with solid fills or strokes. Convert text and dashed strokes to paths, flatten effects and remove links.");
			return false;
		}
		FTCHARToUTF8 Data(*Geometry.XML);
		TArray<char> Buffer;
		Buffer.SetNumUninitialized(Data.Length()+1);
		FMemory::Memcpy(Buffer.GetData(),Data.Get(),Data.Length()+1);
		NSVGimage* Image=nsvgParse(Buffer.GetData(),"px",96.f);
		ON_SCOPE_EXIT { if (Image) nsvgDelete(Image); };
		Error=TEXT("The SVG needs a visible shape and a valid artboard or viewBox.");
		if (!Image || !Image->shapes || !FMath::IsFinite(Image->width) || !FMath::IsFinite(Image->height) ||
			Image->width<.001f || Image->height<.001f || Image->width>1.e7f || Image->height>1.e7f) return false;
		const float Scale=Size/FMath::Max(Image->width,Image->height);
		int32 Points=0;
		double Distance=0;
		for (auto* Shape=Image->shapes; Shape; Shape=Shape->next)
		{
			if (!FMath::IsFinite(Shape->opacity) || !FMath::IsFinite(Shape->strokeWidth) || !FMath::IsFinite(Shape->miterLimit) ||
				Shape->strokeDashCount!=0 || FMath::Abs(Shape->miterLimit)>256 ||
				(Shape->stroke.type!=NSVG_PAINT_NONE && FMath::Abs(Shape->strokeWidth*Scale)>4*Size)) return false;
			for (auto* Path=Shape->paths; Path; Path=Path->next)
			{
				Points+=Path->npts;
				if (Points>75000) { Error=TEXT("Simplify the SVG to fewer than 25,000 curve segments."); return false; }
				for (int32 I=0; I<2*Path->npts; ++I)
				{
					const float V=Path->pts[I];
					if (!FMath::IsFinite(V) || FMath::Abs(V*Scale)>8*Size) return false;
					if (I>1) Distance+=FMath::Abs(V-Path->pts[I-2])*Scale;
				}
			}
			if (Distance>4096.*Size) { Error=TEXT("Simplify the paths in this SVG."); return false; }
		}
		auto* Raster=nsvgCreateRasterizer();
		if (!Raster) return false;
		TArray<uint8> BGRA;
		BGRA.SetNumUninitialized(Size*Size*4);
		nsvgRasterize(Raster,Image,(Size-Scale*Image->width)*.5f,(Size-Scale*Image->height)*.5f,Scale,BGRA.GetData(),Size,Size,Size*4);
		nsvgDeleteRasterizer(Raster);
		// Black-only logos on clear backgrounds are silhouettes. For a two-tone
		// plate, light areas transmit, black areas and transparent holes block.
		Gray.SetNumUninitialized(Size*Size);
		uint8 Peak=0,Alpha=0;
		for (int32 I=0; I<Gray.Num(); ++I)
		{
			const uint8* C=BGRA.GetData()+4*I;
			const int32 Luma=(C[2]*54+C[1]*183+C[0]*19+128)>>8;
			Gray[I]=uint8((Luma*C[3]+127)/255);
			Peak=FMath::Max(Peak,Gray[I]);
			Alpha=FMath::Max(Alpha,C[3]);
		}
		if (!Alpha) { Gray.Reset(); return false; }
		if (!Peak) for (int32 I=0; I<Gray.Num(); ++I) Gray[I]=BGRA[4*I+3];
		Error.Reset();
		return true;
	}

	static UTexture2D* Upload(const TArray<uint8>& Gray)
	{
		UTexture2D* Texture=UTexture2D::CreateTransient(Size,Size,PF_G8);
		if (!Texture) return nullptr;
		Texture->SRGB=false;
		Texture->NeverStream=true;
		Texture->Filter=TF_Trilinear;
		Texture->AddressX=Texture->AddressY=TA_Clamp;
		auto& Mips=Texture->GetPlatformData()->Mips;
		// Construct a linear coverage pyramid once. Retain subpixel detail in
		// distant views instead of selecting one source texel per screen pixel.
		TArray<uint8> Pixels=Gray;
		for (int32 W=Size; W>0; W/=2)
		{
			if (W<Size)
			{
				for (int32 Y=0; Y<W; ++Y)
					for (int32 X=0; X<W; ++X)
					{
						const int32 I=4*Y*W+2*X;
						Pixels[Y*W+X]=uint8((Pixels[I]+Pixels[I+1]+Pixels[I+2*W]+Pixels[I+2*W+1]+2)/4);
					}
				Mips.Add(new FTexture2DMipMap(W,W,1));
			}
			auto& Bulk=Mips[Mips.Num()-1].BulkData;
			Bulk.Lock(LOCK_READ_WRITE);
			FMemory::Memcpy(Bulk.Realloc(int64(W)*W),Pixels.GetData(),W*W);
			Bulk.Unlock();
		}
		Texture->UpdateResource();
		return Texture;
	}

	struct FCachedArtwork
	{
		FString Source;
		TWeakObjectPtr<UTexture2D> Mask;
	};

	// Keep one recent CPU raster for the import -> preview -> apply path.
	// Other entries only retain validated source and a weak texture reference.
	static bool Resolve(const FString& SVG, FString& Error, TArray<uint8>* Gray, UTexture2D** Texture)
	{
		static FCriticalSection Guard;
		FScopeLock Lock(&Guard);
		static TMap<FGuid,FCachedArtwork> Known;
		static int32 SourceChars=0;
		static TArray<uint8> LastPixels;
		static FGuid LastID;
		if (Gray) Gray->Reset();
		Error.Reset();
		if (SVG.Len()>MaxBytes) { Error=TEXT("Choose an SVG up to 1 MiB."); return false; }
		const FGuid ID=FGuid::NewDeterministicGuid(SVG);
		FCachedArtwork* Entry=Known.Find(ID);
		if (Entry && Entry->Source.Equals(SVG,ESearchCase::CaseSensitive))
		{
			if (!Gray && !Texture) return true;
			if (Texture && Entry->Mask.IsValid()) { *Texture=Entry->Mask.Get(); return true; }
		}
		else
		{
			if (Known.Num()>=128 || SourceChars+SVG.Len()>8*MaxBytes) { Known.Reset(); SourceChars=0; }
			Entry=nullptr;
		}
		if (!Entry || LastID!=ID)
		{
			LastID.Invalidate();
			if (!Decode(SVG,LastPixels,Error)) return false;
			LastID=ID;
			if (!Entry)
			{
				Entry=&Known.Add(ID,FCachedArtwork{SVG,nullptr});
				SourceChars+=SVG.Len();
			}
		}
		if (Gray) *Gray=LastPixels;
		if (Texture)
		{
			*Texture=Upload(LastPixels);
			Entry->Mask=*Texture;
		}
		return true;
	}

	bool Validate(const FString& SVG, FString& Error)
	{
		return Resolve(SVG,Error,nullptr,nullptr);
	}

	bool Rasterize(const FString& SVG, TArray<uint8>& Gray, FString& Error)
	{
		return Resolve(SVG,Error,&Gray,nullptr);
	}

	UTexture2D* GetMask(const FString& SVG)
	{
		check(IsInGameThread());
		FString Error;
		UTexture2D* Result=nullptr;
		Resolve(SVG,Error,nullptr,&Result);
		return Result;
	}
}
