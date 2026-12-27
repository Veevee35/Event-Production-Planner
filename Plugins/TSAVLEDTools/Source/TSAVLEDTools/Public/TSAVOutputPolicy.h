// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "TSAVOutputPolicy.generated.h"

enum class ETSAVOutput : uint8 { Midi, ArtNet, DMX, Visca, NDI, Count };

/** A local operator decision. Loading a project or undoing an edit cannot rearm outputs. */
UCLASS()
class TSAVLEDTOOLS_API UTSAVOutputPolicy final : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	static UTSAVOutputPolicy* Find(const UObject* Context);
	static bool Blocked(const UObject* Context, ETSAVOutput Port);
	bool Locked(ETSAVOutput Port) const {return (Mask & (1u << uint8(Port)))!=0;}
	bool Any() const {return Mask!=0;}
	bool All() const {return Mask==AllPorts;}
	void LockAll() {Mask=AllPorts;}
	void Permit(ETSAVOutput Port) {Mask&=~(1u << uint8(Port));}
private:
	static constexpr uint32 AllPorts=(1u << uint8(ETSAVOutput::Count))-1u;
	uint32 Mask=0;
};
