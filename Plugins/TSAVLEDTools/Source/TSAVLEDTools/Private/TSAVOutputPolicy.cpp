// Copyright TSAV. All Rights Reserved.
#include "TSAVOutputPolicy.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

UTSAVOutputPolicy* UTSAVOutputPolicy::Find(const UObject* Context)
{
	auto* World=Context?Context->GetWorld():nullptr;
	auto* App=World?World->GetGameInstance():nullptr;
	return App?App->GetSubsystem<UTSAVOutputPolicy>():nullptr;
}

bool UTSAVOutputPolicy::Blocked(const UObject* Context,ETSAVOutput Port)
{
	const auto* Policy=Find(Context);
	return Policy && Policy->Locked(Port);
}
