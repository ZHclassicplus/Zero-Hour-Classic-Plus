/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

/***********************************************************************************************
 ***              C O N F I D E N T I A L  ---  W E S T W O O D  S T U D I O S               ***
 ***********************************************************************************************
 *                                                                                             *
 *                 Project Name : WWPhys                                                       *
 *                                                                                             *
 *                     $Archive:: /Commando/Code/ww3d2/lightenvironment.h                     $*
 *                                                                                             *
 *              Original Author:: Greg Hjelstrom                                               *
 *                                                                                             *
 *                      $Author:: Kenny Mitchell                                              $*
 *                                                                                             *
 *                     $Modtime:: 06/27/02 9:23a                                              $*
 *                                                                                             *
 *                    $Revision:: 5                                                           $*
 *                                                                                             *
 * 06/27/02 KM Shader system light environment updates                                       *
 *---------------------------------------------------------------------------------------------*
 * Functions:                                                                                  *
 * - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - */

#if defined(_MSC_VER)
#pragma once
#endif

#ifndef LIGHTENVIRONMENT_H
#define LIGHTENVIRONMENT_H

#include "always.h"
#include "vector3.h"


class Matrix3D;
class LightClass;


/**
** LightEnvironmentClass
** This class represents an approximation of the local lighting for a given point.  The idea
** is to collect all of the point light sources affecting an object at any given time and
** create temporary directional light sources representing them.  Any distance or directional
** attenuation will be precalculated into the overall intensity of the light and a vector from
** the light source to the center of the bounding sphere of the model will be used as the 
** directional component.
** In addition, the engine will provide the ambient component which will be determined by
** a combination of the ambient setting for the level and sampling the light maps in the area.
**
** Notes:
** - will need fast collection of the lights affecting any one given object
** - intensity of these lights should take into account attenuation of the original light
** - intensity should also take into account spot attenuation (no-per vertex atten...)
** - we need the direction of the lights in eye-space
** - the ambient light from all lights should be added into the ambient light (not just scene)
*/
class LightEnvironmentClass 
{
public:

	LightEnvironmentClass(void);
	~LightEnvironmentClass(void);

	/*
	** Usage (starting from scratch each frame):
	** - Reset the object
	** - Set the scene ambient light (will be derived from lightmap sampling probably)
	** - Add in all overlapping lights, this object will keep the most important ones
	** - When ready to render, call Pre_Render_Update and push into the gerd.
	**
	** Usage (caching the lights, only done if the object and the lights are not moving)
	** - Reset and collect the lights once and keep this object around
	** - When ready to render, call Pre_Render_Update and push into the gerd.
	*/
	void					Reset(const Vector3 & object_center,const Vector3 & scene_ambient);
	void					Add_Light(const LightClass & light);
	void					Add_Tinted_Light(const LightClass & light, const Vector3 & tint);		///< (G420) a directional one with so much more diffuse; the light itself is not touched
	void					Pre_Render_Update(const Matrix3D & camera_tm);
	void					Add_Fill_Light(void);
	void					Calculate_Fill_Light(void);
	void					Set_Fill_Intensity(float intensity)			{ InstancedKey.Key = NULL; FillIntensity = intensity; }

	/*
	** (2026-11-25) The instanced draws' light key of this lighting (dx8renderer.cpp,
	** Instanced_Light_Key), when it was made once with the lighting (RTS3DScene::planWalkLighting) rather
	** than once a mesh.  Every change to the lighting forgets it, and a copy of the lighting never carries
	** it, so it is only ever the key of the values it was made from.
	*/
	void					Set_Instanced_Key(const void * key, unsigned long long hash)	{ InstancedKey.Key = key; InstancedKey.Hash = hash; }
	const void *		Peek_Instanced_Key(void) const				{ return InstancedKey.Key; }
	const void *		Peek_Instanced_Key_Line(void) const		{ return &InstancedKey; }		///< (G415) to be asked of memory
	unsigned long long	Get_Instanced_Key_Hash(void) const		{ return InstancedKey.Hash; }

	/*
	** Accessors 
	*/
	const Vector3 &	Get_Equivalent_Ambient(void) const			{ return OutputAmbient; }
	void Set_Output_Ambient(Vector3& oa) { InstancedKey.Key = NULL; OutputAmbient = oa; }
	int					Get_Light_Count(void) const					{ return LightCount; }
	const Vector3 &	Get_Light_Direction(int i)	const				{ return InputLights[i].Direction; }
	const Vector3 &	Get_Light_Diffuse(int i) const				{ return InputLights[i].Diffuse; }	

	bool isPointLight(int i) const {return InputLights[i].m_point;} 
	float getPointIrad(int i) const {return InputLights[i].m_innerRadius;} 
	float getPointOrad(int i) const {return InputLights[i].m_outerRadius;} 
	const Vector3 &	getPointDiffuse(int i) const				{ return InputLights[i].m_diffuse; }	
	const Vector3 &	getPointAmbient(int i) const				{ return InputLights[i].m_ambient; }	
 	const Vector3 &	getPointCenter(int i)	const				{ return InputLights[i].m_center; }

	/*
	** Lighting LOD.  This is a static setting that is used to convert weak diffuse lights
	** into pure ambient lights.
	*/
	static void			Set_Lighting_LOD_Cutoff(float inten);
	static float		Get_Lighting_LOD_Cutoff(void);

	static int			Get_Max_Lights() { return MAX_LIGHTS; }
	enum { MAX_LIGHTS = 4 };	//Made this public, so other code can tell how many lights are allowed. - MW

	inline bool operator== (const LightEnvironmentClass& that) const
	{
		if (LightCount!=that.LightCount) return false;
		bool dif=!(ObjectCenter==that.ObjectCenter);
		dif|=OutputAmbient!=that.OutputAmbient;
		for (int i=0;i<LightCount;++i) {
			dif|=!(OutputLights[i].Diffuse==that.OutputLights[i].Diffuse);
			dif|=!(OutputLights[i].Direction==that.OutputLights[i].Direction);
			if (dif) return false;
		}
		return true;
	}

protected:

	struct InputLightStruct;
	void					Take_Light(const LightClass & light, InputLightStruct & new_light);

	struct InputLightStruct
	{
		void				Init(const LightClass & light,const Vector3 & object_center);
		void				Init_From_Point_Or_Spot_Light(const LightClass & light,const Vector3 & object_center);
		void				Init_From_Directional_Light(const LightClass & light,const Vector3 & object_center);
		float				Contribution(void);

		Vector3			Direction;
		Vector3			Ambient;
		Vector3			Diffuse;
		bool				DiffuseRejected;
		
		bool				m_point;
		Vector3			m_center;
		float				m_innerRadius;
		float				m_outerRadius;
		Vector3			m_ambient;
		Vector3			m_diffuse;

	};
	
	struct OutputLightStruct
	{
		void				Init(const InputLightStruct & input,const Matrix3D & camera_tm);
		
		Vector3			Direction;						// direction to the light.
		Vector3			Diffuse;							// diffuse color * attenuation
	};

	/*
	** Member variables
	*/
	int					LightCount;
	Vector3				ObjectCenter;					// center of the object to be lit
	InputLightStruct	InputLights[MAX_LIGHTS];	// Sorted list of input lights from the greatest contributor to the least

	Vector3				OutputAmbient;					// scene ambient + lights' ambients
	OutputLightStruct	OutputLights[MAX_LIGHTS];	// ouput lights

	InputLightStruct 	FillLight;						// Used to store the calculated fill light
	float					FillIntensity;					// Used to determine how strong the fill light should be

	// (2026-11-25) Set_Instanced_Key's: starts empty, and a copy of it is empty
	struct InstancedKeyRef
	{
		InstancedKeyRef(void) : Key(NULL), Hash(0) {}
		InstancedKeyRef(const InstancedKeyRef &) : Key(NULL), Hash(0) {}
		InstancedKeyRef & operator=(const InstancedKeyRef &) { Key = NULL; Hash = 0; return *this; }
		const void *			Key;
		unsigned long long	Hash;
	};
	InstancedKeyRef		InstancedKey;
};


#endif //LIGHTENVIRONMENT_H

