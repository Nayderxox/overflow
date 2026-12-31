#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "Interfaces/IHttpRequest.h"
#include "OverflowMlHttpClient.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnOverflowMlResponse, bool, bSuccess, const FString&, JsonPayload);

/**
 * Lightweight HTTP client talking to the local Python FastAPI Blood-Smear ML service.
 */
UCLASS(BlueprintType)
class OVERFLOW_API UOverflowMlHttpClient : public UObject
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Overflow|ML")
    FString BaseUrl = TEXT("http://127.0.0.1:8000");

    UPROPERTY(BlueprintAssignable, Category = "Overflow|ML")
    FOnOverflowMlResponse OnMlResponse;

    UFUNCTION(BlueprintCallable, Category = "Overflow|ML")
    void RequestClassifyBatch(const FString& Difficulty = TEXT("clean"), int32 Seed = 777);

    UFUNCTION(BlueprintCallable, Category = "Overflow|ML")
    void RequestBiasCurve();

private:
    void HandleResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bConnectedSuccessfully);
};
