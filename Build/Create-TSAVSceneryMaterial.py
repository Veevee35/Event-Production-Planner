"""Create the cooked colored material for TSAV event seating, rooms and staging."""
import unreal

folder = "/Game/TSAV/Materials"
name = "M_TSAVScenery"
if unreal.EditorAssetLibrary.does_asset_exist(folder + "/" + name):
    raise RuntimeError("Scenery material exists. Inspect it before regenerating.")
material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
    name, folder, unreal.Material, unreal.MaterialFactoryNew())
material.set_editor_property("used_with_instanced_static_meshes", True)
material.set_editor_property("two_sided", True)
edit = unreal.MaterialEditingLibrary
prop = unreal.MaterialProperty

def parameter(kind, label, value, x, y):
    expr = edit.create_material_expression(material, kind, x, y)
    expr.set_editor_property("parameter_name", label)
    expr.set_editor_property("default_value", value)
    return expr

tint = parameter(unreal.MaterialExpressionVectorParameter, "Color", unreal.LinearColor(0.09, 0.1, 0.13, 1), -800, -50)
rough = parameter(unreal.MaterialExpressionScalarParameter, "Roughness", 0.72, -400, 400)
fill = parameter(unreal.MaterialExpressionScalarParameter, "Fill", 0.16, -800, 200)
mix = edit.create_material_expression(material, unreal.MaterialExpressionMultiply, -400, 125)
assert edit.connect_material_expressions(tint, "", mix, "A")
assert edit.connect_material_expressions(fill, "", mix, "B")
assert edit.connect_material_property(tint, "", prop.MP_BASE_COLOR)
assert edit.connect_material_property(mix, "", prop.MP_EMISSIVE_COLOR)
assert edit.connect_material_property(rough, "", prop.MP_ROUGHNESS)
# Shaders are compiled by the Windows cook.
assert unreal.EditorAssetLibrary.save_loaded_asset(material, only_if_is_dirty=False)
unreal.log("TSAV_SCENERY_CREATED")
