// Copyright TSAV. All Rights Reserved.
#pragma once

class UStaticMesh;

namespace TSAVFurniture
{
	enum class EModel { Chair, Round, Communal, Classroom, Setting, Podium, Cocktail, Sofa, Coffee, Lounge, Stool, Count };
	/** Shared runtime meshes in centimetres. Origin at floor level, or on the table for a setting. */
	UStaticMesh* Model(EModel Kind);
}
