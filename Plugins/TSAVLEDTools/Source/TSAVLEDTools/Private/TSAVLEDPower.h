// Copyright TSAV. All Rights Reserved.
#pragma once

#include "Dom/JsonObject.h"

namespace TSAVLEDPower
{
	// A panel and a wall both describe a cabinet. Never treat missing or invalid
	// electrical data in older shows as an operator-confirmed specification.
	template<class T>
	void Normalize(T& Actor)
	{
		auto NormalizeNumber = [&Actor](float& Value, float Min, float Max, float Default)
		{
			if (!FMath::IsFinite(Value) || !FMath::IsWithinInclusive(Value, Min, Max))
			{
				Value = Default;
				Actor.bPanelPowerConfirmed = false;
			}
		};
		NormalizeNumber(Actor.PanelWatts, 1.f, 10000.f, 200.f);
		NormalizeNumber(Actor.PanelPowerFactor, .01f, 1.f, .95f);
		NormalizeNumber(Actor.CircuitVolts, 1.f, 1000.f, 120.f);
		if (!FMath::IsWithinInclusive(Actor.PanelsPerCircuit, 1, 4096))
		{
			Actor.PanelsPerCircuit = 8;
			Actor.bPanelPowerConfirmed = false;
		}
	}

	template<class T>
	void Write(FJsonObject& Json, const T& Actor)
	{
		Json.SetNumberField(TEXT("panelWatts"), Actor.PanelWatts);
		Json.SetNumberField(TEXT("panelPowerFactor"), Actor.PanelPowerFactor);
		Json.SetNumberField(TEXT("circuitVolts"), Actor.CircuitVolts);
		Json.SetNumberField(TEXT("panelsPerCircuit"), Actor.PanelsPerCircuit);
		Json.SetBoolField(TEXT("panelPowerConfirmed"), Actor.bPanelPowerConfirmed);
	}

	template<class T>
	void Read(const FJsonObject& Json, T& Actor)
	{
		double Watts = 200., Factor = .95, Volts = 120., Count = 8.;
		bool bComplete = Json.TryGetNumberField(TEXT("panelWatts"), Watts);
		bComplete &= Json.TryGetNumberField(TEXT("panelPowerFactor"), Factor);
		bComplete &= Json.TryGetNumberField(TEXT("circuitVolts"), Volts);
		bComplete &= Json.TryGetNumberField(TEXT("panelsPerCircuit"), Count);
		Actor.PanelWatts = static_cast<float>(Watts);
		Actor.PanelPowerFactor = static_cast<float>(Factor);
		Actor.CircuitVolts = static_cast<float>(Volts);
		Actor.PanelsPerCircuit = FMath::IsWithinInclusive(Count, 1., 4096.) && Count == FMath::FloorToDouble(Count)
			? static_cast<int32>(Count) : 0;
		bool bConfirmed = false;
		Actor.bPanelPowerConfirmed = bComplete && Json.TryGetBoolField(TEXT("panelPowerConfirmed"), bConfirmed) && bConfirmed;
		Normalize(Actor);
	}
}
