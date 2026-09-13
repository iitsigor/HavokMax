// Havok's hkQsTransform operates on transform components
// 3ds Max operates on matrices
// custom controller is needed to separate the transform parts
// this is to avoid shear (skew) and translation scaling

#include "datas/master_printer.hpp"
#include "HavokMax.h"
#include <plugapi.h>

static const TCHAR _className[] = _T("QsController");

class QsController : public Control, public HavokMaxV2 {
private:
	Control *posControl;
	Control *rotControl;
	Control *scaleControl;
	DWORD    inheritFlags;

	// Reference / sub-anim indices. Not present in the original declaration,
	// but NumRefs()==3 needs *some* indexing scheme, so this is the minimal
	// addition required to implement GetReference/SetReference/SubAnim below.
	enum { REF_POS, REF_ROT, REF_SCL, NUM_REFS };
public:
	QsController(BOOL loading = FALSE);
	~QsController();

	BOOL IsLeaf() override;
	Control* GetPositionController() override;
	Control* GetRotationController() override;
	Control* GetScaleController() override;
	BOOL SetPositionController(Control* c) override;
	BOOL SetRotationController(Control* c) override;
	BOOL SetScaleController(Control* c) override;
	BOOL AssignController(Animatable *control, int subAnim) override;

	void GetValue(TimeValue t, void* val, Interval& valid, GetSetMethod method) override;
	void SetValue(TimeValue t, void* val, int commit, GetSetMethod method) override;

	DWORD GetInheritanceFlags() override;
	BOOL SetInheritanceFlags(DWORD f, BOOL keepPos = TRUE) override;

	int NumRefs() override;
	RefTargetHandle GetReference(int i) override;
	void SetReference(int i, RefTargetHandle rtarg) override;
	RefResult NotifyRefChanged(const Interval& changeInt, RefTargetHandle hTarget,
		PartID& partID, RefMessage message, BOOL propagate) override;

	int NumSubs() override;
	Animatable* SubAnim(int i) override;
	int SubNumToRefNum(int subNum) override;

	int NumParamBlocks() override;
	IParamBlock2* GetParamBlock(int i) override;
	IParamBlock2* GetParamBlockByID(BlockID id) override;

	IOResult Save(ISave* isave) override;
	IOResult Load(ILoad* iload) override;

	BOOL CanCopyAnim() override;
	void Copy(Control *from) override;
	BaseInterface* GetInterface(Interface_ID id) override;

	Class_ID ClassID() override;
	SClass_ID SuperClassID() override;

# if VERSION_3DSMAX_B >= VERSION_3DSMAX_E(2022)
	void GetClassName(MSTR& s, bool localized);
	TSTR SubAnimName(int i, bool localized) override;
#else
	void GetClassName(TSTR& s) override;
	TSTR SubAnimName(int i) override;
#endif

	void DeleteThis() override;
	RefTargetHandle Clone(RemapDir& remap) override;
};

class : public ClassDesc2 {
public:
	int IsPublic() { return TRUE; }
	void *Create(BOOL loading) { return new QsController(loading); }
	const TCHAR *ClassName() { return _className; }
	SClass_ID SuperClassID() { return CTRL_MATRIX3_CLASS_ID; }
	Class_ID ClassID() { return QsController_CLASS_ID; }
	const TCHAR *Category() { return NULL; }
	const TCHAR *InternalName() { return _className; }
	HINSTANCE HInstance() { return hInstance; }
	const TCHAR *NonLocalizedClassName() { return _className; }
} QsControllerDesc;

ClassDesc2 *GetQsControllerDesc() { return &QsControllerDesc; }

Class_ID  QsController::ClassID() { return QsController_CLASS_ID; }

SClass_ID QsController::SuperClassID() { return CTRL_MATRIX3_CLASS_ID; }
# if VERSION_3DSMAX_B >= VERSION_3DSMAX_E(2022)
void      QsController::GetClassName(TSTR& s, bool localized) { s = _className; }
#else
void      QsController::GetClassName(TSTR& s) { s = _className; }
#endif

void      QsController::DeleteThis() { delete this; }

RefTargetHandle QsController::Clone(RemapDir& remap) {
	QsController* newCtrl = new QsController(TRUE); // TRUE: skip default sub-controller creation
	newCtrl->inheritFlags = inheritFlags;

	if (posControl)   newCtrl->ReplaceReference(REF_POS, remap.CloneRef(posControl));
	if (rotControl)   newCtrl->ReplaceReference(REF_ROT, remap.CloneRef(rotControl));
	if (scaleControl) newCtrl->ReplaceReference(REF_SCL, remap.CloneRef(scaleControl));

	BaseClone(this, newCtrl, remap);
	return newCtrl;
}

QsController::QsController(BOOL loading)
	: posControl(NULL), rotControl(NULL), scaleControl(NULL), inheritFlags(INHERIT_ALL) {
	if (!loading) {
		// NewDefaultPositionController/RotationController/ScaleController are
		// exported by control.h; mirrors how CATTransformOffset seeds its own
		// sub-controllers with NewDefaultMatrix3Controller() when not loading.
		ReplaceReference(REF_POS, NewDefaultPositionController());
		ReplaceReference(REF_ROT, NewDefaultRotationController());
		ReplaceReference(REF_SCL, NewDefaultScaleController());
	}
}

QsController::~QsController() {
	DeleteAllRefs();
}

//////////////////////////////////////////////////////////////////////////////
// Sub-controller access

Control* QsController::GetPositionController() { return posControl; }
Control* QsController::GetRotationController() { return rotControl; }
Control* QsController::GetScaleController() { return scaleControl; }

BOOL QsController::SetPositionController(Control* c) {
	if (!c) return FALSE;
	ReplaceReference(REF_POS, c);
	NotifyDependents(FOREVER, PART_ALL, REFMSG_CHANGE);
	return TRUE;
}

BOOL QsController::SetRotationController(Control* c) {
	if (!c) return FALSE;
	ReplaceReference(REF_ROT, c);
	NotifyDependents(FOREVER, PART_ALL, REFMSG_CHANGE);
	return TRUE;
}

BOOL QsController::SetScaleController(Control* c) {
	if (!c) return FALSE;
	ReplaceReference(REF_SCL, c);
	NotifyDependents(FOREVER, PART_ALL, REFMSG_CHANGE);
	return TRUE;
}

BOOL QsController::IsLeaf() {
	return FALSE;
}

BOOL QsController::AssignController(Animatable *control, int subAnim) {
	if (!control) return FALSE;

	switch (SubNumToRefNum(subAnim)) {
	case REF_POS: ReplaceReference(REF_POS, (Control*)control); break;
	case REF_ROT: ReplaceReference(REF_ROT, (Control*)control); break;
	case REF_SCL: ReplaceReference(REF_SCL, (Control*)control); break;
	default: return FALSE;
	}

	NotifyDependents(FOREVER, PART_ALL, REFMSG_CHANGE);
	return TRUE;
}


//////////////////////////////////////////////////////////////////////////////
// Value interface
//
// Functions responsible for getting or setting transforms from the controller
// GetValue() retrieves the transforms (hierarchy processing included)
// SetValue() manipulates sub controllers (via methods such as gizmos or scripts)

static void StripParentScale(Matrix3& mat, DWORD inheritFlags) {
	// Re-normalize any axis whose scale inheritance bit is OFF, so that
	// axis no longer carries the parent's scale into this node's position.
	for (int axis = 0; axis < 3; axis++) {
		DWORD bit = INHERIT_SCL_X << axis;
		if (!(inheritFlags & bit)) {
			Point3 row = mat.GetRow(axis);
			float len = Length(row);
			if (len > 1e-8f)
				mat.SetRow(axis, row / len);
		}
	}
}

void QsController::GetValue(TimeValue t, void* val, Interval& valid, GetSetMethod method) {
	if (!posControl || !rotControl || !scaleControl) return;

	Matrix3* mat = (Matrix3*)val;

	if (method == CTRL_RELATIVE) {
		// IncomingRot -> IncomingPos (absolute) -> ControllerPos -> ControllerRot -> IncomingScale -> ControllerScale
		// Matrix needs to be decomped into parts otherwise applying rotation as-is will cause skew
		Matrix3 parentTM;
		parentTM.IdentityMatrix();

		AffineParts parts;
		decomp_affine(*mat, &parts);

		parentTM.SetRotate(parts.q);
		parentTM.SetRow(3, parts.t);

		// for flags
		StripParentScale(*mat, inheritFlags);

		posControl->GetValue(t, &parentTM, valid, CTRL_RELATIVE);
		rotControl->GetValue(t, &parentTM, valid, CTRL_RELATIVE);

		parentTM.SetRow(0, parentTM.GetRow(0) * parts.k.x * parts.f);
		parentTM.SetRow(1, parentTM.GetRow(1) * parts.k.y * parts.f);
		parentTM.SetRow(2, parentTM.GetRow(2) * parts.k.z * parts.f);
		scaleControl->GetValue(t, &parentTM, valid, CTRL_RELATIVE);

		*mat = parentTM;
	}
	else {
		// CTRL_ABSOLUTE is practically irrelevant for Matrix3 controllers
		mat->IdentityMatrix();
		posControl->GetValue(t, mat, valid, CTRL_RELATIVE);
		rotControl->GetValue(t, mat, valid, CTRL_RELATIVE);
		scaleControl->GetValue(t, mat, valid, CTRL_RELATIVE);
	}
}

void QsController::SetValue(TimeValue t, void* val, int commit, GetSetMethod method) {
	UNREFERENCED_PARAMETER(method); // ignored for Matrix3 controllers per control.h

	if (!posControl || !rotControl || !scaleControl) return;

	SetXFormPacket* pkt = (SetXFormPacket*)val;

	switch (pkt->command) {
	case XFORM_MOVE: {
		Point3 localP = VectorTransform(pkt->tmAxis * Inverse(pkt->tmParent), pkt->p);
		posControl->SetValue(t, &localP, commit, CTRL_RELATIVE);
	}
	break;

	case XFORM_ROTATE: {
		// AngAxis (aa) can represent revolution unlike q
		Point3 localAxis = Normalize(VectorTransform(pkt->tmAxis * Inverse(pkt->tmParent), pkt->aa.axis));
		AngAxis localAA(localAxis, pkt->aa.angle);
		rotControl->SetValue(t, &localAA, commit, CTRL_RELATIVE);
	}
	break;

	case XFORM_SCALE: {
		ScaleValue sv(pkt->p);
		scaleControl->SetValue(t, &sv, commit, CTRL_RELATIVE);
	}
	break;

	case XFORM_SET: {
		// sets an entire matrix. usually done from scripts
		AffineParts parts;
		decomp_affine(pkt->tmAxis, &parts);

		Point3 pos = parts.t;
		Quat rot = parts.q;
		ScaleValue scl(parts.k * parts.f);

		posControl->SetValue(t, &pos, commit, CTRL_ABSOLUTE);
		rotControl->SetValue(t, &rot, commit, CTRL_ABSOLUTE);
		scaleControl->SetValue(t, &scl, commit, CTRL_ABSOLUTE);
	}
	break;
	}
}

//////////////////////////////////////////////////////////////////////////////
// Inheritance flags - your customization surface, consumed by GetValue above

DWORD QsController::GetInheritanceFlags() { return inheritFlags; }

BOOL QsController::SetInheritanceFlags(DWORD f, BOOL keepPos) {
	UNREFERENCED_PARAMETER(keepPos); // TODO: compensate position if TRUE, see below
	inheritFlags = f;
	NotifyDependents(FOREVER, PART_ALL, REFMSG_CHANGE);
	return TRUE;
}

//////////////////////////////////////////////////////////////////////////////
// Reference system

int QsController::NumRefs() { return NUM_REFS; }

RefTargetHandle QsController::GetReference(int i) {
	switch (i) {
	case REF_POS: return posControl;
	case REF_ROT: return rotControl;
	case REF_SCL: return scaleControl;
	default:      return NULL;
	}
}

void QsController::SetReference(int i, RefTargetHandle rtarg) {
	switch (i) {
	case REF_POS: posControl = (Control*)rtarg; break;
	case REF_ROT: rotControl = (Control*)rtarg; break;
	case REF_SCL: scaleControl = (Control*)rtarg; break;
	}
}

RefResult QsController::NotifyRefChanged(const Interval& /*changeInt*/, RefTargetHandle hTarget,
	PartID& /*partID*/, RefMessage message, BOOL /*propagate*/) {
	switch (message) {
	case REFMSG_CHANGE:
		break;
	case REFMSG_TARGET_DELETED:
		if (posControl == hTarget) posControl = NULL;
		if (rotControl == hTarget) rotControl = NULL;
		if (scaleControl == hTarget) scaleControl = NULL;
		break;
	}
	return REF_SUCCEED;
}

//////////////////////////////////////////////////////////////////////////////
// Sub-anim system

int QsController::NumSubs() { return NUM_REFS; }

Animatable* QsController::SubAnim(int i) {
	switch (i) {
	case REF_POS: return posControl;
	case REF_ROT: return rotControl;
	case REF_SCL: return scaleControl;
	default:      return NULL;
	}
}

#if VERSION_3DSMAX_B >= VERSION_3DSMAX_E(2022)
TSTR QsController::SubAnimName(int i, bool localized) {
	switch (i) {
	case REF_POS: return _T("Position");
	case REF_ROT: return _T("Rotation");
	case REF_SCL: return _T("Scale");
	default:      return _T("");
	}
}
#else
TSTR QsController::SubAnimName(int i) {
	switch (i) {
	case REF_POS: return _T("Position");
	case REF_ROT: return _T("Rotation");
	case REF_SCL: return _T("Scale");
	default:      return _T("");
	}
}
#endif

int QsController::SubNumToRefNum(int subNum) { return subNum; }

//////////////////////////////////////////////////////////////////////////////
// Param blocks - unused, but pure virtual in Animatable, so must be defined

int QsController::NumParamBlocks() { return 0; }
IParamBlock2* QsController::GetParamBlock(int) { return NULL; }
IParamBlock2* QsController::GetParamBlockByID(BlockID) { return NULL; }

//////////////////////////////////////////////////////////////////////////////
// Copy/paste

BOOL QsController::CanCopyAnim() { return TRUE; }

//////////////////////////////////////////////////////////////////////////////
// Persistence
//
// posControl/rotControl/scaleControl are References and are saved/loaded
// automatically by the reference system (mirrors CATTransformOffset, which
// only persists its own non-reference data - flags there, inheritFlags here).

#define QSCONTROLLER_CHUNK_INHERITFLAGS 0x0100

IOResult QsController::Save(ISave* isave) {
	ULONG nb;
	isave->BeginChunk(QSCONTROLLER_CHUNK_INHERITFLAGS);
	IOResult res = isave->Write(&inheritFlags, sizeof(DWORD), &nb);
	isave->EndChunk();
	return res;
}

IOResult QsController::Load(ILoad* iload) {
	IOResult res;
	ULONG nb;
	while (IO_OK == (res = iload->OpenChunk())) {
		if (iload->CurChunkID() == QSCONTROLLER_CHUNK_INHERITFLAGS)
			iload->Read(&inheritFlags, sizeof(DWORD), &nb);
		iload->CloseChunk();
		if (res != IO_OK) return res;
	}
	return IO_OK;
}

//////////////////////////////////////////////////////////////////////////////
// Interface routing

void QsController::Copy(Control *from) {
	if (from->GetPositionController() && from->GetRotationController() && from->GetScaleController()) {
		if (posControl)   posControl->Copy(from->GetPositionController());
		if (rotControl)   rotControl->Copy(from->GetRotationController());
		if (scaleControl) scaleControl->Copy(from->GetScaleController());
	}
	else {
		Interval iv = FOREVER;
		Matrix3 mat;
		mat.IdentityMatrix();
		from->GetValue(0, &mat, iv, CTRL_RELATIVE);

		AffineParts parts;
		decomp_affine(mat, &parts);

		if (posControl)   posControl->SetValue(0, &parts.t, TRUE, CTRL_ABSOLUTE);
		if (rotControl)   rotControl->SetValue(0, &parts.q, TRUE, CTRL_ABSOLUTE);
		if (scaleControl) { ScaleValue sv(parts.k); scaleControl->SetValue(0, &sv, TRUE, CTRL_ABSOLUTE); }
	}

	NotifyDependents(FOREVER, PART_ALL, REFMSG_CHANGE);
}

BaseInterface* QsController::GetInterface(Interface_ID id) {
	return Control::GetInterface(id);
}