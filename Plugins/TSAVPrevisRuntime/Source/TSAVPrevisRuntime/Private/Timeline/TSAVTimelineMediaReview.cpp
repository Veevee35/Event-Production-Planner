// Copyright TSAV. All Rights Reserved.
#include "Timeline/TSAVTimelineAudio.h"

#if !UE_BUILD_SHIPPING
#include "HAL/FileManager.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "TSAVPrevisRuntime.h"

bool TSAVVerifyTimelineMedia(FString& Error)
{
#if PLATFORM_WINDOWS
	// No media is read from the user's library. This directory is inside the
	// per-run isolated packaged test folder. The UI review reuses Count-in.wav.
	const FString Directory=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("TimelineQA"));
	if (!IFileManager::Get().MakeDirectory(*Directory,true)) { Error=TEXT("Unable to prepare media QA directory."); return false; }
	auto Check=[&](const TCHAR* Name,const TArray<uint8>& Data)
	{
		const FString File=Directory/Name;
		double Seconds=0;
		if (!FFileHelper::SaveArrayToFile(Data,*File)) { Error=FString::Printf(TEXT("Cannot save %s in QA directory."),Name); return false; }
		if (!FTSAVTimelineAudio::Probe(File,Seconds,Error) || !FTSAVTimelineAudio::VerifySilentPlayback(File,Error))
		{
			Error=FString(Name)+TEXT(" failed. ")+Error;
			return false;
		}
		// MP3 encoders can add a few frames of padding.
		if (!FMath::IsNearlyEqual(Seconds,1.,.1)) { Error=FString::Printf(TEXT("%s duration %.3f"),Name,Seconds); return false; }
		return true;
	};

	// One second of 48 kHz mono PCM16 silence. Only the 44-byte WAVE header is nonzero.
	TArray<uint8> Wav={
		'R','I','F','F',0x24,0x77,1,0,'W','A','V','E','f','m','t',' ',16,0,0,0,
		1,0,1,0,0x80,0xbb,0,0,0,0x77,1,0,2,0,16,0,'d','a','t','a',0,0x77,1,0};
	Wav.AddZeroed(96000);
	if (!Check(TEXT("Count-in.wav"),Wav)) return false;

	// Encoded once from those same zero bytes using the installed FFmpeg.
	// libmp3lame 64k, reservoir disabled, no Xing or ID3. All 43 frames are identical.
	TArray<uint8> Frame,Mp3;
	if (!FBase64::Decode(
		TEXT("//tUxAADwAABpAAAACAAADSAAAAETEFNRTMuMTAwAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA")
		TEXT("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA")
		TEXT("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"),Frame) || Frame.Num()!=192)
	{
		Error=TEXT("Invalid test MP3 frame.");
		return false;
	}
	for (int32 I=0; I<43; ++I) Mp3.Append(Frame);
	if (!Check(TEXT("Silence.mp3"),Mp3)) return false;

	// QuickTime container with AAC-LC, 96k, bitexact flags, no metadata.
	TArray<uint8> Mov;
	if (!FBase64::Decode(
		TEXT("AAAAFGZ0eXBxdCAgAAACAHF0ICAAAAAId2lkZQAAAMhtZGF0ARggBwEYIAcBGCAHARggBwEYIAcBGCAHARggBwEYIAcBGCAHARgg")
		TEXT("BwEYIAcBGCAHARggBwEYIAcBGCAHARggBwEYIAcBGCAHARggBwEYIAcBGCAHARggBwEYIAcBGCAHARggBwEYIAcBGCAHARggBwEY")
		TEXT("IAcBGCAHARggBwEYIAcBGCAHARggBwEYIAcBGCAHARggBwEYIAcBGCAHARggBwEYIAcBGCAHARggBwEYIAcBGCAHARggBwEYIAcB")
		TEXT("GCAHAAADFW1vb3YAAABsbXZoZAAAAAAAAAAAAAAAAAAAA+gAAAPoAAEAAAEAAAAAAAAAAAAAAAABAAAAAAAAAAAAAAAAAAAAAQAA")
		TEXT("AAAAAAAAAAAAAAAAQAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAIAAAKhdHJhawAAAFx0a2hkAAAAAwAAAAAAAAAAAAAA")
		TEXT("AQAAAAAAAAPoAAAAAAAAAAAAAAABAQAAAAABAAAAAAAAAAAAAAAAAAAAAQAAAAAAAAAAAAAAAAAAQAAAAAAAAAAAAAAAAAAAJGVk")
		TEXT("dHMAAAAcZWxzdAAAAAAAAAABAAAD6AAABAAAAQAAAAACGW1kaWEAAAAgbWRoZAAAAAAAAAAAAAAAAAAAu4AAAL+Af/8AAAAAAC1o")
		TEXT("ZGxyAAAAAG1obHJzb3VuAAAAAAAAAAAAAAAADFNvdW5kSGFuZGxlcgAAAcRtaW5mAAAAEHNtaGQAAAAAAAAAAAAAACxoZGxyAAAA")
		TEXT("AGRobHJ1cmwgAAAAAAAAAAAAAAAAC0RhdGFIYW5kbGVyAAAAJGRpbmYAAAAcZHJlZgAAAAAAAAABAAAADHVybCAAAAABAAABXHN0")
		TEXT("YmwAAAC6c3RzZAAAAAAAAAABAAAAqm1wNGEAAAAAAAAAAQABAAAAAAAAAAEAEP/+AAC7gAAAAAAEAAAAAAAAAAAAAAAAAgAAAF53")
		TEXT("YXZlAAAADGZybWFtcDRhAAAADG1wNGEAAAAAAAAANmVzZHMAAAAAA4CAgCUAAQAEgICAF0AVAAAAAAF3AAAABd8FgICABRGIVuUA")
		TEXT("BoCAgAECAAAACAAAAAAAAAAYY2hhbgAAAAAAZAABAAAAAAAAAAAAAAAgc3R0cwAAAAAAAAACAAAALwAABAAAAAABAAADgAAAABxz")
		TEXT("dHNjAAAAAAAAAAEAAAABAAAAMAAAAAEAAAAUc3RzegAAAAAAAAAEAAAAMAAAABRzdGNvAAAAAAAAAAEAAAAkAAAAGnNncGQBAAAA")
		TEXT("cm9sbAAAAAIAAAAB//8AAAAcc2JncAAAAAByb2xsAAAAAQAAADAAAAAB"),Mov) || Mov.Num()!=1017)
	{
		Error=TEXT("Invalid test movie.");
		return false;
	}
	if (!Check(TEXT("Silence.mov"),Mov)) return false;

	const FString Invalid=Directory/TEXT("Damaged.wav");
	const TArray<uint8> Truncated={'R','I','F','F',0,0,0,0};
	double Seconds=0;
	FString Message;
	if (!FFileHelper::SaveArrayToFile(Truncated,*Invalid) || FTSAVTimelineAudio::Probe(Invalid,Seconds,Message) ||
		Message.IsEmpty() || Seconds!=0.)
	{
		Error=TEXT("Invalid audio file was not rejected.");
		return false;
	}
	UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_TIMELINE_MEDIA_PASS wav=1 mp3=1 mov_aac=1 seek=1 invalid=1"));
#endif
	return true;
}
#endif
