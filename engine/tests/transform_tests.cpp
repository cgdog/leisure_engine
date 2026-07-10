#include <leisure/core/transform.h>

#include <memory>

#include <gtest/gtest.h>

namespace leisure {
namespace {

void ExpectVec3Near(const Vec3& actual, const Vec3& expected) {
    EXPECT_NEAR(actual.x, expected.x, 0.0001f);
    EXPECT_NEAR(actual.y, expected.y, 0.0001f);
    EXPECT_NEAR(actual.z, expected.z, 0.0001f);
}

}  // namespace

TEST(TransformTest, UpdateAppliesLocalPositionAndScaleToWorldTransform) {
    Transform transform;
    transform.SetPosition(Vec3(1.0f, 2.0f, 3.0f));
    transform.SetScale(Vec3(2.0f, 3.0f, 4.0f));

    transform.Update();

    ExpectVec3Near(transform.GetWorldPosition(), Vec3(1.0f, 2.0f, 3.0f));
    ExpectVec3Near(transform.GetWorldScale(), Vec3(2.0f, 3.0f, 4.0f));
}

TEST(TransformTest, SetLocalMatrixDecomposesTranslationRotationAndScale) {
    const Mat4 matrix =
        Translate(Mat4(1.0f), Vec3(3.0f, -2.0f, 5.0f)) *
        Mat4Cast(AngleAxis(Radians(35.0f), Normalize(Vec3(0.0f, 1.0f, 1.0f)))) *
        Scale(Mat4(1.0f), Vec3(2.0f, 3.0f, 4.0f));
    Transform transform;

    ASSERT_TRUE(transform.SetLocalMatrix(matrix));
    transform.Update();

    for (size_t column = 0; column < 4; ++column) {
        for (size_t row = 0; row < 4; ++row) {
            EXPECT_NEAR(
                transform.GetLocalMatrix()[column][row],
                matrix[column][row], 0.0001f);
        }
    }
}

TEST(TransformTest, ParentWorldTransformAffectsChildWorldPosition) {
    Transform parent;
    Transform child;
    parent.SetPosition(Vec3(10.0f, 0.0f, 0.0f));
    child.SetPosition(Vec3(1.0f, 2.0f, 3.0f));

    child.SetParent(&parent);
    parent.Update();

    EXPECT_EQ(child.GetParent(), &parent);
    ExpectVec3Near(child.GetWorldPosition(), Vec3(11.0f, 2.0f, 3.0f));
}

TEST(TransformTest, ParentChangesMarkChildWorldTransformDirty) {
    Transform parent;
    Transform child;
    parent.SetPosition(Vec3(10.0f, 0.0f, 0.0f));
    child.SetPosition(Vec3(1.0f, 2.0f, 3.0f));
    child.SetParent(&parent);
    parent.Update();

    parent.SetPosition(Vec3(20.0f, 0.0f, 0.0f));
    parent.Update();

    ExpectVec3Near(child.GetWorldPosition(), Vec3(21.0f, 2.0f, 3.0f));
}

TEST(TransformTest, SetParentNullDetachesFromOldParent) {
    Transform parent;
    Transform child;
    parent.SetPosition(Vec3(10.0f, 0.0f, 0.0f));
    child.SetPosition(Vec3(1.0f, 2.0f, 3.0f));
    child.SetParent(&parent);
    parent.Update();

    child.SetParent(nullptr);
    child.Update();

    EXPECT_TRUE(parent.GetChildren().empty());
    EXPECT_EQ(child.GetParent(), nullptr);
    ExpectVec3Near(child.GetWorldPosition(), Vec3(1.0f, 2.0f, 3.0f));
}

TEST(TransformTest, RemoveChildClearsChildParent) {
    Transform parent;
    auto child = std::make_shared<Transform>();
    parent.SetPosition(Vec3(10.0f, 0.0f, 0.0f));
    child->SetPosition(Vec3(1.0f, 2.0f, 3.0f));
    parent.AddChild(child.get());
    parent.Update();

    parent.RemoveChild(child.get());
    child->Update();

    EXPECT_TRUE(parent.GetChildren().empty());
    EXPECT_EQ(child->GetParent(), nullptr);
    ExpectVec3Near(child->GetWorldPosition(), Vec3(1.0f, 2.0f, 3.0f));
}

TEST(TransformTest, AddChildReparentsFromOldParentAndAvoidsDuplicates) {
    Transform first_parent;
    Transform second_parent;
    auto child = std::make_shared<Transform>();

    first_parent.AddChild(child.get());
    second_parent.AddChild(child.get());
    second_parent.AddChild(child.get());

    EXPECT_TRUE(first_parent.GetChildren().empty());
    ASSERT_EQ(second_parent.GetChildren().size(), 1u);
    EXPECT_EQ(second_parent.GetChildren().front(), child.get());
    EXPECT_EQ(child->GetParent(), &second_parent);
}

}  // namespace leisure
