#include "require.hpp"
#include <opxy/core/FixedString.hpp>
#include <opxy/core/Optional.hpp>
#include <opxy/core/Result.hpp>
#include <opxy/core/Span.hpp>
#include <opxy/core/Utility.hpp>

using namespace opxy::core;

enum class Error : unsigned char {
    Missing,
    Busy,
};

struct Id {
    constexpr explicit Id(int number) : number(number)
    {
    }
    int number;
};

using Reading = Result<Id, Error>;
using Write = Result<void, Error>;

static_assert(IsIntegral<const volatile unsigned long long>::kValue);
static_assert(!IsIntegral<int&>::kValue && !IsIntegral<float>::kValue);
static_assert(IsEnum<Error>::kValue && !IsIntegral<Error>::kValue);
static_assert(IsSame<UnderlyingType<Error>, unsigned char>::kValue);
static_assert(IsSame<RemoveCvRef<const volatile int&&>, int>::kValue);
static_assert(IsSame<EnableIf<true, int>, Conditional<false, Id, int>>::kValue);
static_assert(IsSame<decltype(opxy::core::move("a")), const char(&&)[2]>::kValue);
static_assert(IsSame<decltype(forward<int>(2)), int&&>::kValue);
static_assert(IsSame<decltype(forward<int&>(*static_cast<int*>(nullptr))), int&>::kValue);

static_assert(__is_trivially_copyable(Optional<Id>));
static_assert(__is_trivially_copyable(Reading));
static_assert(__is_trivially_copyable(Write));
static_assert(!Optional<Id>{} && Optional<Id>{}.valueOr(Id{3}).number == 3);
static_assert(Optional<Id>{Id{1}}.value().number == 1);
static_assert(Reading::success(Id{4}).value().number == 4);
static_assert(Reading::failure(Error::Missing).error() == Error::Missing);
static_assert(Write::success() && !Write::failure(Error::Busy));
static_assert(Write::failure(Error::Missing).error() == Error::Missing);
static_assert(Span<int>{}.begin() == Span<int>{}.end());
static_assert(FixedString<0>{}.append(""));

constexpr bool exercise()
{
    int samples[] = {3, 5};
    Span<int> view(samples);
    swap(view[0], view[1]);
    Span<const int> observed(samples);
    FixedString<4> name;
    return observed.size() == 2 && observed[0] == 5 && samples[1] == 3 &&
           name.append("xy") && name.append(name.cStr()) && name.size() == name.capacity() &&
           !name.append("!") && name.cStr()[3] == 'y' && name.cStr()[4] == '\0';
}

static_assert(exercise());

int main()
{
    OPXY_REQUIRE(exercise());
    int samples[] = {1, 2, 3};
    Span<int> view(samples);
    for (int& sample : view) {
        ++sample;
    }
    OPXY_REQUIRE(samples[0] == 2 && samples[2] == 4 && view.data() == samples);
    OPXY_REQUIRE(&forward<int&>(samples[1]) == &samples[1]);
    Reading reading = Reading::failure(Error::Busy);
    OPXY_REQUIRE(!reading && reading.error() == Error::Busy);
    reading = Reading::success(Id{0});
    OPXY_REQUIRE(reading && reading.value().number == 0);
    Optional<int> amount{0};
    OPXY_REQUIRE(amount && amount.valueOr(1) == 0);
    amount = Optional<int>{};
    OPXY_REQUIRE(!amount && amount.valueOr(1) == 1);
    FixedString<3> text;
    OPXY_REQUIRE(text.append("a") && !text.append("bcd") && !text.append(nullptr));
    OPXY_REQUIRE(text.size() == 1 && text.cStr()[0] == 'a' && text.cStr()[1] == '\0');
    text.clear();
    OPXY_REQUIRE(text.empty() && text.cStr()[0] == '\0' && text.append("xyz"));
    OPXY_REQUIRE(!FixedString<0>{}.append("x"));
    return 0;
}
