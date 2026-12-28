// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVLightingShowWidget.h"
#include "UI/STSAVLightingShowPanel.h"

TSharedRef<SWidget> UTSAVLightingShowWidget::RebuildWidget()
{
	auto Panel=SNew(STSAVLightingShowPanel).World(GetWorld()).GuideBack(GuideBack).GuideNext(GuideNext).OnClose(FSimpleDelegate::CreateWeakLambda(this, [this] { RemoveFromParent(); }));
#if !UE_BUILD_SHIPPING
	Preview=Panel;
#endif
	return Panel;
}
